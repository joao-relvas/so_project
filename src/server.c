#include "server.h"
#include "board.h"
#include "parser.h"
#include "protocol.h"
#include "display.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <signal.h>
#include <errno.h>
#include <semaphore.h>

// Pipe de registro onde clientes se conectam
#define REGISTER_PIPE "/tmp/pacmanist_register"
#define MAX_SESSIONS 10  // Máximo de jogos simultâneos
#define TOP_CLIENTS_FILE "top5_clients.txt"  // Arquivo gerado pelo SIGUSR1

// Variável global para detectar recepção de SIGUSR1
// volatile sig_atomic_t = tipo seguro para uso em signal handlers
static volatile sig_atomic_t sigusr1_received = 0;

// Estrutura que representa uma sessão de jogo (um cliente conectado)
// Cada cliente tem suas próprias threads e estado de jogo
typedef struct {
    int active;        // 1 se slot está ocupado, 0 se livre
    int session_id;    // ID único da sessão
    char req_pipe_path[MAX_PIPE_PATH_LENGTH + 1];   // Pipe para receber comandos
    char notif_pipe_path[MAX_PIPE_PATH_LENGTH + 1]; // Pipe para enviar updates
    int req_pipe_fd;   // File descriptor do req_pipe
    int notif_pipe_fd; // File descriptor do notif_pipe
    
    board_t board;     // Estado do jogo deste cliente
    // Threads desta sessão
    pthread_t session_thread;   // Thread principal da sessão
    pthread_t pacman_thread;    // Thread que processa comandos do cliente
    pthread_t update_thread;    // Thread que envia updates para cliente
    pthread_t* ghost_threads;   // Array de threads (uma por fantasma)
    
    int should_stop;   // Flag para parar threads
    int advance_level; // Flag para avançar nível
    int current_level; // Nível atual (1, 2, 3, ...)
    pthread_mutex_t session_mutex;  // Protege estado da sessão
} session_t;

// Estrutura global do servidor - contém todas as sessões e configurações
typedef struct {
    char* levels_dir;           // Diretório com arquivos .lvl
    int max_games;              // Máximo de jogos simultâneos (limitado por semáforo)
    char* register_pipe_name;   // Nome do pipe de registro
    session_t sessions[MAX_SESSIONS];  // Array de sessões
    pthread_mutex_t sessions_mutex;    // Protege acesso ao array sessions
    sem_t available_slots;      // Semáforo: controla quantas sessões podem estar ativas
    int running;                // 1 se servidor está rodando, 0 para shutdown
} server_t;

static server_t server;

// Signal handler para SIGUSR1 - gera arquivo com top 5 clientes
// Apenas seta flag (async-signal-safe), processamento real feito depois
void sigusr1_handler(int signum) {
    (void)signum;
    sigusr1_received = 1;
    // Use write() que é async-signal-safe (não printf!)
    const char msg[] = "SIGUSR1 handler called!\n";
    write(STDOUT_FILENO, msg, sizeof(msg) - 1);
}

// Gera arquivo com top 5 clientes ordenados por pontuação
// Chamada quando SIGUSR1 é recebido
void generate_top5_file() {
    typedef struct {
        int session_id;
        int points;
    } client_score_t;
    
    client_score_t scores[MAX_SESSIONS];
    int count = 0;
    
    // Coleta pontuações de todas as sessões ativas
    // IMPORTANTE: usa locks para acesso seguro
    pthread_mutex_lock(&server.sessions_mutex);
    for (int i = 0; i < MAX_SESSIONS; i++) {
        if (server.sessions[i].active) {
            scores[count].session_id = server.sessions[i].session_id;
            
            // Get accumulated points from board
            pthread_mutex_lock(&server.sessions[i].board.game_state_mutex);
            scores[count].points = server.sessions[i].board.accumulated_points;
            pthread_mutex_unlock(&server.sessions[i].board.game_state_mutex);
            
            count++;
        }
    }
    pthread_mutex_unlock(&server.sessions_mutex);
    
    // Ordena por pontuação (ordem decrescente) usando bubble sort
    for (int i = 0; i < count - 1; i++) {
        for (int j = i + 1; j < count; j++) {
            if (scores[j].points > scores[i].points) {
                client_score_t temp = scores[i];
                scores[i] = scores[j];
                scores[j] = temp;
            }
        }
    }
    
    // Write to file
    FILE* f = fopen(TOP_CLIENTS_FILE, "w");
    if (f) {
        fprintf(f, "Top 5 Clients by Score\n");
        fprintf(f, "======================\n\n");
        
        int limit = count < 5 ? count : 5;
        for (int i = 0; i < limit; i++) {
            fprintf(f, "%d. Client ID: %d - Points: %d\n", 
                    i + 1, scores[i].session_id, scores[i].points);
        }
        
        fclose(f);
        printf("Top 5 clients file generated: %s\n", TOP_CLIENTS_FILE);
    } else {
        perror("Failed to create top 5 clients file");
    }
}

// Helper: lê exatamente 'size' bytes do fd (trata interrupções)
// Retorna: número de bytes lidos (size em sucesso, <size em EOF/erro)
// IMPORTANTE: trata EINTR e checa SIGUSR1
static ssize_t read_exact(int fd, void* buf, size_t size) {
    size_t total = 0;
    while (total < size) {
        ssize_t r = read(fd, (char*)buf + total, size - total);
        if (r <= 0) {
            if (r == 0) return total; // EOF
            if (errno == EINTR) {
                // Interrompido por signal - checa SIGUSR1
                if (sigusr1_received) {
                    sigusr1_received = 0;
                    printf("SIGUSR1 received during read! Generating top 5 clients file...\n");
                    generate_top5_file();
                }
                continue;
            }
            return r;
        }
        total += r;
    }
    return total;
}

// Helper: escreve exatamente 'size' bytes no fd (trata interrupções)
// Retorna: size em sucesso, <size em erro
static ssize_t write_exact(int fd, const void* buf, size_t size) {
    size_t total = 0;
    while (total < size) {
        ssize_t w = write(fd, (char*)buf + total, size - total);
        if (w <= 0) {
            if (errno == EINTR) continue;
            return w;
        }
        total += w;
    }
    return total;
}

// Thread que envia atualizações do board para o cliente periodicamente
// Serializa board em board_msg_t + dados e envia pelo notif_pipe
// Para quando should_stop=1
void* board_update_thread(void* arg) {
    session_t* session = (session_t*)arg;
    board_t* board = &session->board;
    
    // Block SIGUSR1 in this thread
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    
    while (1) {
        pthread_mutex_lock(&session->session_mutex);
        int stop = session->should_stop;
        int notif_fd = session->notif_pipe_fd;
        pthread_mutex_unlock(&session->session_mutex);

        if (stop) break;
        if (notif_fd < 0) break;
        
        // Prepara mensagem de board
        board_msg_t msg;
        msg.op_code = OP_CODE_BOARD;
        // Lê estado do board com lock (thread-safe)
        pthread_mutex_lock(&board->game_state_mutex);
        msg.width = board->width;
        msg.height = board->height;
        msg.tempo = board->tempo;
        msg.victory = board->victory;
        msg.game_over = board->game_over;
        msg.accumulated_points = board->accumulated_points;
        pthread_mutex_unlock(&board->game_state_mutex);
        
        // Write message header
        if (write_exact(notif_fd, &msg, sizeof(msg)) != sizeof(msg)) {
            break;
        }
        
        // Serializa board data com dots e portais
        // Converte representação interna para formato de exibição
        char* board_data = malloc(board->width * board->height);
        if (board_data) {
            pthread_rwlock_rdlock(&board->state_lock);
            for (int i = 0; i < board->height * board->width; i++) {
                char cell = board->board[i].content;
                
                // Convert internal representation to display format
                if (cell == 'W') {
                    board_data[i] = 'X';  // Wall
                } else if (cell == 'P') {
                    board_data[i] = 'C';  // Pacman
                } else if (cell == ' ') {
                    if (board->board[i].has_portal) {
                        board_data[i] = '@';  // Portal
                    } else if (board->board[i].has_dot) {
                        board_data[i] = '.';  // Dot
                    } else {
                        board_data[i] = ' ';  // Empty
                    }
                } else {
                    board_data[i] = cell;  // M for monsters, etc
                }
            }
            pthread_rwlock_unlock(&board->state_lock);
            
            if (write_exact(notif_fd, board_data, board->width * board->height) != (ssize_t)(board->width * board->height)) {
                free(board_data);
                break;
            }
            free(board_data);
        }
        
        // Sleep for tempo milliseconds
        usleep(board->tempo * 1000);
    }
    
    return NULL;
}

// Thread para processar UM fantasma do servidor
// Similar à versão standalone mas roda no contexto do servidor
void* ghost_thread(void* arg) {
    typedef struct {
        session_t* session;
        int ghost_index;
    } ghost_arg_t;
    
    ghost_arg_t* garg = (ghost_arg_t*)arg;
    session_t* session = garg->session;
    int ghost_index = garg->ghost_index;
    board_t* board = &session->board;
    
    // Bloqueia SIGUSR1 nesta thread (só main thread processa)
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    
    free(garg);  // Libera argumento alocado
    
    while (1) {
        pthread_mutex_lock(&session->session_mutex);
        int stop = session->should_stop;
        pthread_mutex_unlock(&session->session_mutex);
        if (stop) break;
        pthread_mutex_lock(&board->game_state_mutex);
        int game_over = board->game_over;
        int victory = board->victory;
        pthread_mutex_unlock(&board->game_state_mutex);
        
        if (game_over || victory) {
            break;
        }
        
        if (ghost_index >= board->n_ghosts) {
            break;
        }
        
        ghost_t* ghost = &board->ghosts[ghost_index];
        
        if (ghost->n_moves > 0) {
            int idx = ghost->current_move % ghost->n_moves;
            command_t* cmd = &ghost->moves[idx];
            pthread_mutex_lock(&board->ghost_mutex[ghost_index]);
            int result = move_ghost(board, ghost_index, cmd);
            pthread_mutex_unlock(&board->ghost_mutex[ghost_index]);
            
                if (result == DEAD_PACMAN) {
                    pthread_mutex_lock(&board->game_state_mutex);
                    board->game_over = 1;
                    pthread_mutex_unlock(&board->game_state_mutex);
                    pthread_mutex_lock(&session->session_mutex);
                    session->should_stop = 1;
                    pthread_mutex_unlock(&session->session_mutex);
                    break;
                }
        }
        
        usleep(board->tempo * 1000);
    }
    
    return NULL;
}

// Thread que processa comandos do cliente (pacman)
// Lê do req_pipe, executa move_pacman, atualiza estado
void* pacman_thread(void* arg) {
    session_t* session = (session_t*)arg;
    board_t* board = &session->board;
    
    // Bloqueia SIGUSR1 nesta thread
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    
    while (!session->should_stop) {
        char buffer[2];
        
        pthread_mutex_lock(&session->session_mutex);
        int req_fd = session->req_pipe_fd;
        pthread_mutex_unlock(&session->session_mutex);
        
        if (req_fd < 0) break;
        
        // Lê opcode do comando (bloqueante)
        ssize_t n = read_exact(req_fd, buffer, 1);
        if (n <= 0) {
            break;  // Cliente desconectou
        }
        
        char op_code = buffer[0];
        
        if (op_code == OP_CODE_DISCONNECT) {
            // Cliente pediu desconexão
            pthread_mutex_lock(&session->session_mutex);
            session->should_stop = 1;
            pthread_mutex_unlock(&session->session_mutex);
            break;
        }
        else if (op_code == OP_CODE_PLAY) {
            // Comando de movimento
            if (read_exact(req_fd, buffer + 1, 1) != 1) {
                break;
            }
            
            char command = buffer[1];
            pthread_mutex_lock(&board->game_state_mutex);
            int game_over = board->game_over;
            int victory = board->victory;
            pthread_mutex_unlock(&board->game_state_mutex);

            if (!game_over && !victory && board->n_pacmans > 0) {
                command_t cmd;
                cmd.command = command;
                cmd.turns = 1;
                cmd.turns_left = 1;

                // Para jogo interativo: remove delay de passo
                pacman_t* pac = &board->pacmans[0];
                pac->waiting = 0;
                pac->passo = 0;
                
                pthread_mutex_lock(&board->pacman_mutex);
                int result = move_pacman(board, 0, &cmd);
                
                if (result == REACHED_PORTAL) {
                    // Atingiu portal: marca para avançar nível
                    pthread_mutex_unlock(&board->pacman_mutex);
                    pthread_mutex_lock(&board->game_state_mutex);
                    board->next_level = 1;
                    board->victory = 1;
                    pthread_mutex_unlock(&board->game_state_mutex);
                    pthread_mutex_lock(&session->session_mutex);
                    session->advance_level = 1;
                    session->should_stop = 1;
                    pthread_mutex_unlock(&session->session_mutex);
                    break;
                }
                else if (result == DEAD_PACMAN) {
                    // Morreu: termina sessão
                    pthread_mutex_unlock(&board->pacman_mutex);
                    pthread_mutex_lock(&board->game_state_mutex);
                    board->game_over = 1;
                    pthread_mutex_unlock(&board->game_state_mutex);
                    pthread_mutex_lock(&session->session_mutex);
                    session->should_stop = 1;
                    pthread_mutex_unlock(&session->session_mutex);
                    break;
                }
                
                // Atualiza pontos acumulados
                if (board->n_pacmans > 0) {
                    pthread_mutex_lock(&board->game_state_mutex);
                    board->accumulated_points = board->pacmans[0].points;
                    pthread_mutex_unlock(&board->game_state_mutex);
                }
                
                pthread_mutex_unlock(&board->pacman_mutex);
            }
        }
    }
    
    return NULL;
}

// Inicializa board para uma sessão (carrega nível específico)
// carry_points: pontos acumulados de níveis anteriores
// Retorna: 0 em sucesso, -1 em erro
static int init_session_board(session_t* session, const char* levels_dir, int level_idx, int carry_points) {
    board_t* board = &session->board;
    
    // Inicializa mutexes do board
    pthread_mutex_init(&board->game_state_mutex, NULL);
    pthread_mutex_init(&board->pacman_mutex, NULL);
    pthread_mutex_init(&board->display_mutex, NULL);
    pthread_rwlock_init(&board->state_lock, NULL);
    
    for (int i = 0; i < MAX_GHOSTS; i++) {
        pthread_mutex_init(&board->ghost_mutex[i], NULL);
    }
    
    // Load level
    char level_path[512];
    snprintf(level_path, sizeof(level_path), "%s/%d.lvl", levels_dir, level_idx);
    
    if (read_level(board, level_path, (char*)levels_dir) != 0) {
        fprintf(stderr, "Failed to load level: %s\n", level_path);
        return -1;
    }
    
    // Load pacman
    if (read_pacman(board, carry_points) != 0) {
        fprintf(stderr, "Failed to load pacman\n");
        return -1;
    }
    
    // Load ghosts
    if (read_ghosts(board) != 0) {
        fprintf(stderr, "Failed to load ghosts\n");
        return -1;
    }
    
    // Initialize game state
    board->game_running = 1;
    board->game_over = 0;
    board->victory = 0;
    board->next_level = 0;
    board->accumulated_points = carry_points;
    
    // Initialize position mutexes
    for (int i = 0; i < board->width * board->height; i++) {
        pthread_mutex_init(&board->board[i].lock, NULL);
        pthread_mutex_init(&board->board[i].pos_mutex, NULL);
    }
    
    return 0;
}

// Clean up board resources
static void cleanup_board(board_t* board) {
    if (board->board) {
        for (int i = 0; i < board->width * board->height; i++) {
            pthread_mutex_destroy(&board->board[i].lock);
            pthread_mutex_destroy(&board->board[i].pos_mutex);
        }
        free(board->board);
        board->board = NULL;
    }
    
    if (board->pacmans) {
        free(board->pacmans);
        board->pacmans = NULL;
    }
    
    if (board->ghosts) {
        free(board->ghosts);
        board->ghosts = NULL;
    }
    
    pthread_mutex_destroy(&board->game_state_mutex);
    pthread_mutex_destroy(&board->pacman_mutex);
    pthread_mutex_destroy(&board->display_mutex);
    pthread_rwlock_destroy(&board->state_lock);
    
    for (int i = 0; i < MAX_GHOSTS; i++) {
        pthread_mutex_destroy(&board->ghost_mutex[i]);
    }
}

// Thread gerenciadora de sessão - roda níveis sequencialmente
// Cria sub-threads (pacman, ghosts, update) para cada nível
// Avança níveis quando advance_level=1, termina quando game_over=1
void* session_thread(void* arg) {
    session_t* session = (session_t*)arg;
    
    // Bloqueia SIGUSR1 nesta thread
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    
    int carry_points = 0;
    session->current_level = session->current_level > 0 ? session->current_level : 1;

    // Loop de níveis: continua até não haver mais .lvl
    while (1) {
        char level_path[512];
        snprintf(level_path, sizeof(level_path), "%s/%d.lvl", server.levels_dir, session->current_level);
        if (access(level_path, F_OK) != 0) {
            break; // Não há mais níveis
        }

        session->should_stop = 0;
        session->advance_level = 0;

        if (init_session_board(session, server.levels_dir, session->current_level, carry_points) != 0) {
            fprintf(stderr, "Failed to initialize session board for level %d\n", session->current_level);
            break;
        }
        
        printf("Session %d: Board initialized (level %d)\n", session->session_id, session->current_level);
        
        // Create pacman thread
        if (pthread_create(&session->pacman_thread, NULL, pacman_thread, session) != 0) {
            fprintf(stderr, "Failed to create pacman thread\n");
            session->should_stop = 1;
            cleanup_board(&session->board);
            break;
        }
        
        // Create ghost threads
        board_t* board = &session->board;
        session->ghost_threads = malloc(sizeof(pthread_t) * board->n_ghosts);
        
        if (!session->ghost_threads && board->n_ghosts > 0) {
            perror("malloc ghost_threads");
            session->should_stop = 1;
            cleanup_board(&session->board);
            break;
        }
        
        for (int i = 0; i < board->n_ghosts; i++) {
            typedef struct {
                session_t* session;
                int ghost_index;
            } ghost_arg_t;
            
            ghost_arg_t* garg = malloc(sizeof(ghost_arg_t));
            if (!garg) {
                perror("malloc ghost_arg");
                continue;
            }
            garg->session = session;
            garg->ghost_index = i;
            
            if (pthread_create(&session->ghost_threads[i], NULL, ghost_thread, garg) != 0) {
                fprintf(stderr, "Failed to create ghost thread %d\n", i);
                free(garg);
            }
        }
        
        // Create board update thread
        if (pthread_create(&session->update_thread, NULL, board_update_thread, session) != 0) {
            fprintf(stderr, "Failed to create update thread\n");
            session->should_stop = 1;
        }
        
        // Wait for threads to finish
        pthread_join(session->pacman_thread, NULL);
        pthread_join(session->update_thread, NULL);
        
        for (int i = 0; i < board->n_ghosts; i++) {
            pthread_join(session->ghost_threads[i], NULL);
        }
        
        free(session->ghost_threads);
        
        // Preserve points for next level
        pthread_mutex_lock(&board->game_state_mutex);
        carry_points = board->accumulated_points;
        pthread_mutex_unlock(&board->game_state_mutex);

        // Cleanup
        cleanup_board(board);

        // Next level?
        pthread_mutex_lock(&session->session_mutex);
        int advance = session->advance_level;
        session->should_stop = 0;
        session->advance_level = 0;
        pthread_mutex_unlock(&session->session_mutex);

        if (advance) {
            session->current_level += 1;
            continue;
        }
        break;
    }

    pthread_mutex_lock(&session->session_mutex);
    if (session->req_pipe_fd >= 0) {
        close(session->req_pipe_fd);
        session->req_pipe_fd = -1;
    }
    if (session->notif_pipe_fd >= 0) {
        close(session->notif_pipe_fd);
        session->notif_pipe_fd = -1;
    }
    pthread_mutex_unlock(&session->session_mutex);
    
    pthread_mutex_lock(&server.sessions_mutex);
    session->active = 0;
    pthread_mutex_unlock(&server.sessions_mutex);
    
    // Release slot for waiting clients
    sem_post(&server.available_slots);
    printf("Session %d: Slot released\n", session->session_id);
    
    printf("Session %d: Terminated\n", session->session_id);
    
    return NULL;
}

// Thread de aceitação de conexões - escuta no register_pipe
// Para cada cliente: 1) Aguarda slot (semáforo), 2) Cria sessão, 3) Lança session_thread
// Processa SIGUSR1 para gerar top5_clients.txt
void* accept_connections(void* arg) {
    (void)arg;
    
    // Setup SIGUSR1 handler (apenas nesta thread principal de conexões)
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigusr1_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART; // Reinicia syscalls quando possível
    if (sigaction(SIGUSR1, &sa, NULL) == -1) {
        perror("sigaction SIGUSR1");
        return NULL;
    }
    
    printf("SIGUSR1 handler installed (PID: %d)\n", getpid());
    printf("Send SIGUSR1 with: kill -SIGUSR1 %d\n", getpid());
    
    // Create register pipe
    unlink(server.register_pipe_name);
    if (mkfifo(server.register_pipe_name, 0666) == -1) {
        perror("mkfifo register");
        return NULL;
    }
    
    printf("Server listening on %s\n", server.register_pipe_name);
    
    while (server.running) {
        // Check if SIGUSR1 was received
        if (sigusr1_received) {
            sigusr1_received = 0;
            printf("SIGUSR1 received! Generating top 5 clients file...\n");
            generate_top5_file();
        }
        
        // Open register pipe for reading (blocks until a client connects)
        int register_fd = open(server.register_pipe_name, O_RDONLY | O_NONBLOCK);
        if (register_fd < 0) {
            if (!server.running) break;
            if (errno == ENXIO) {
                // No writer yet, sleep and retry
                usleep(100000); // 100ms
                continue;
            }
            perror("open register pipe");
            continue;
        }
        
        // Set back to blocking mode for reading
        int flags = fcntl(register_fd, F_GETFL);
        fcntl(register_fd, F_SETFL, flags & ~O_NONBLOCK);
        
        while (server.running) {
            // Check if SIGUSR1 was received
            if (sigusr1_received) {
                sigusr1_received = 0;
                printf("SIGUSR1 received! Generating top 5 clients file...\n");
                generate_top5_file();
            }
            
            // Read connection request
            char op_code;
            ssize_t n = read_exact(register_fd, &op_code, 1);
            
            if (n <= 0) {
                // Client closed connection or error
                break;
            }
            
            if (op_code != OP_CODE_CONNECT) {
                fprintf(stderr, "Invalid op_code received: %d\n", op_code);
                continue;
            }
            
            // Read pipe paths (null-terminated strings)
            char req_pipe_path[MAX_PIPE_PATH_LENGTH + 1] = {0};
            char notif_pipe_path[MAX_PIPE_PATH_LENGTH + 1] = {0};
            
            int idx = 0;
            char ch;
            while (idx < MAX_PIPE_PATH_LENGTH && read_exact(register_fd, &ch, 1) == 1 && ch != '\0') {
                req_pipe_path[idx++] = ch;
            }
            req_pipe_path[idx] = '\0';
            
            idx = 0;
            while (idx < MAX_PIPE_PATH_LENGTH && read_exact(register_fd, &ch, 1) == 1 && ch != '\0') {
                notif_pipe_path[idx++] = ch;
            }
            notif_pipe_path[idx] = '\0';
            
            printf("Connection request: req=%s, notif=%s\n", req_pipe_path, notif_pipe_path);
            
            // Wait for available slot (blocks if server is full)
            printf("Waiting for available slot...\n");
            sem_wait(&server.available_slots);
            printf("Slot acquired, processing connection...\n");
            
            // Find available session slot
            pthread_mutex_lock(&server.sessions_mutex);
            int session_idx = -1;
            
            for (int i = 0; i < MAX_SESSIONS; i++) {
                if (!server.sessions[i].active) {
                    session_idx = i;
                    break;
                }
            }
            
            if (session_idx == -1) {
                pthread_mutex_unlock(&server.sessions_mutex);
                
                // This should not happen, but handle it gracefully
                sem_post(&server.available_slots);
                
                // Send error response
                int notif_fd = open(notif_pipe_path, O_WRONLY);
                if (notif_fd >= 0) {
                    response_msg_t response;
                    response.op_code = OP_CODE_CONNECT;
                    response.result = 1; // Error
                    write_exact(notif_fd, &response, sizeof(response));
                    close(notif_fd);
                }
                
                fprintf(stderr, "No session slot available (internal error)\n");
                continue;
            }
            
            // Initialize session
            session_t* session = &server.sessions[session_idx];
            memset(session, 0, sizeof(session_t));
            
            // Validar tamanho dos paths
            if (strlen(req_pipe_path) > MAX_PIPE_PATH_LENGTH || 
                strlen(notif_pipe_path) > MAX_PIPE_PATH_LENGTH) {
                fprintf(stderr, "Pipe path too long\n");
                sem_post(&server.available_slots);
                pthread_mutex_unlock(&server.sessions_mutex);
                continue;
            }
            
            session->session_id = session_idx;
            session->active = 1;
            session->should_stop = 0;
            session->advance_level = 0;
            session->current_level = 1;
            strncpy(session->req_pipe_path, req_pipe_path, MAX_PIPE_PATH_LENGTH);
            session->req_pipe_path[MAX_PIPE_PATH_LENGTH] = '\0';
            strncpy(session->notif_pipe_path, notif_pipe_path, MAX_PIPE_PATH_LENGTH);
            session->notif_pipe_path[MAX_PIPE_PATH_LENGTH] = '\0';
            pthread_mutex_init(&session->session_mutex, NULL);
            
            pthread_mutex_unlock(&server.sessions_mutex);
            
            // Open notification pipe and send success response
            session->notif_pipe_fd = open(notif_pipe_path, O_WRONLY);
            if (session->notif_pipe_fd < 0) {
                perror("open notif pipe");
                session->active = 0;
                continue;
            }
            
            response_msg_t response;
            response.op_code = OP_CODE_CONNECT;
            response.result = 0; // Success
            
            if (write_exact(session->notif_pipe_fd, &response, sizeof(response)) != sizeof(response)) {
                perror("write response");
                close(session->notif_pipe_fd);
                session->active = 0;
                continue;
            }
            
            // Open request pipe
            session->req_pipe_fd = open(req_pipe_path, O_RDONLY);
            if (session->req_pipe_fd < 0) {
                perror("open req pipe");
                close(session->notif_pipe_fd);
                session->active = 0;
                continue;
            }
            
            // Create session thread
            if (pthread_create(&session->session_thread, NULL, session_thread, session) != 0) {
                perror("pthread_create session");
                close(session->req_pipe_fd);
                close(session->notif_pipe_fd);
                session->active = 0;
                continue;
            }
            
            pthread_detach(session->session_thread);
            
            printf("Session %d: Created successfully\n", session_idx);
        }
        
        close(register_fd);
    }
    
    unlink(server.register_pipe_name);
    return NULL;
}

// Função principal do servidor
// ARGUMENTOS: levels_dir (pasta com .lvl), max_games (limite de sessões), register_pipe (caminho do pipe)
// Inicializa servidor, cria semáforo, lança thread de aceitação
int main(int argc, char* argv[]) {
    if (argc != 4) {
        fprintf(stderr, "Usage: %s <levels_dir> <max_games> <register_pipe>\n", argv[0]);
        return 1;
    }
    
    // Inicializa estrutura global do servidor
    memset(&server, 0, sizeof(server));
    server.levels_dir = argv[1];
    server.max_games = atoi(argv[2]);
    server.register_pipe_name = argv[3];
    server.running = 1;
    
    // Validação de parâmetros
    if (server.max_games <= 0 || server.max_games > MAX_SESSIONS) {
        fprintf(stderr, "Invalid max_games: %d (must be 1-%d)\n", server.max_games, MAX_SESSIONS);
        return 1;
    }
    
    pthread_mutex_init(&server.sessions_mutex, NULL);
    
    // Inicializa semáforo com max_games slots (controla concorrência)
    // Cada sessão consome um slot, sem_wait bloqueia se cheio
    if (sem_init(&server.available_slots, 0, server.max_games) != 0) {
        perror("sem_init");
        return 1;
    }
    
    printf("Semaphore initialized with %d slots\n", server.max_games);
    
    // Initialize all sessions as inactive
    for (int i = 0; i < MAX_SESSIONS; i++) {
        server.sessions[i].active = 0;
        server.sessions[i].req_pipe_fd = -1;
        server.sessions[i].notif_pipe_fd = -1;
    }
    
    printf("PacmanIST Server starting...\n");
    printf("Levels directory: %s\n", server.levels_dir);
    printf("Max games: %d\n", server.max_games);
    printf("Register pipe: %s\n", server.register_pipe_name);
    
    // Ignore SIGPIPE
    signal(SIGPIPE, SIG_IGN);
    
    // Start accept thread
    pthread_t accept_thread;
    if (pthread_create(&accept_thread, NULL, accept_connections, NULL) != 0) {
        perror("pthread_create accept");
        return 1;
    }
    
    // Wait for accept thread
    pthread_join(accept_thread, NULL);
    
    // Cleanup
    sem_destroy(&server.available_slots);
    pthread_mutex_destroy(&server.sessions_mutex);
    
    printf("Server shutdown\n");
    return 0;
}
