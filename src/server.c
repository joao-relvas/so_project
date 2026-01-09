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

#define REGISTER_PIPE "/tmp/pacmanist_register"
#define MAX_SESSIONS 10

typedef struct {
    int active;
    int session_id;
    char req_pipe_path[MAX_PIPE_PATH_LENGTH + 1];
    char notif_pipe_path[MAX_PIPE_PATH_LENGTH + 1];
    int req_pipe_fd;
    int notif_pipe_fd;
    
    board_t board;
    pthread_t session_thread;
    pthread_t pacman_thread;
    pthread_t update_thread;
    pthread_t* ghost_threads;
    
    int should_stop;
    int advance_level;
    int current_level;
    pthread_mutex_t session_mutex;
} session_t;

typedef struct {
    char* levels_dir;
    int max_games;
    char* register_pipe_name;
    session_t sessions[MAX_SESSIONS];
    pthread_mutex_t sessions_mutex;
    int running;
} server_t;

static server_t server;

// Helper functions for reading/writing pipes
static ssize_t read_exact(int fd, void* buf, size_t size) {
    size_t total = 0;
    while (total < size) {
        ssize_t r = read(fd, (char*)buf + total, size - total);
        if (r <= 0) {
            if (r == 0) return total; // EOF
            if (errno == EINTR) continue;
            return r;
        }
        total += r;
    }
    return total;
}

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

// Thread for sending board updates to client
void* board_update_thread(void* arg) {
    session_t* session = (session_t*)arg;
    board_t* board = &session->board;
    
    while (1) {
        pthread_mutex_lock(&session->session_mutex);
        int stop = session->should_stop;
        int notif_fd = session->notif_pipe_fd;
        pthread_mutex_unlock(&session->session_mutex);

        if (stop) break;
        if (notif_fd < 0) break;
        
        // Prepare board message
        board_msg_t msg;
        msg.op_code = OP_CODE_BOARD;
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
        
        // Serialize board data with dots and portals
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

// Thread for processing ghost movements
void* ghost_thread(void* arg) {
    typedef struct {
        session_t* session;
        int ghost_index;
    } ghost_arg_t;
    
    ghost_arg_t* garg = (ghost_arg_t*)arg;
    session_t* session = garg->session;
    int ghost_index = garg->ghost_index;
    board_t* board = &session->board;
    
    free(garg);
    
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

// Thread for processing Pacman movements from client
void* pacman_thread(void* arg) {
    session_t* session = (session_t*)arg;
    board_t* board = &session->board;
    
    while (!session->should_stop) {
        char buffer[2];
        
        pthread_mutex_lock(&session->session_mutex);
        int req_fd = session->req_pipe_fd;
        pthread_mutex_unlock(&session->session_mutex);
        
        if (req_fd < 0) break;
        
        ssize_t n = read_exact(req_fd, buffer, 1);
        if (n <= 0) {
            break;
        }
        
        char op_code = buffer[0];
        
        if (op_code == OP_CODE_DISCONNECT) {
            pthread_mutex_lock(&session->session_mutex);
            session->should_stop = 1;
            pthread_mutex_unlock(&session->session_mutex);
            break;
        }
        else if (op_code == OP_CODE_PLAY) {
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

                // For interactive play, ensure Pacman is immediately responsive
                pacman_t* pac = &board->pacmans[0];
                pac->waiting = 0;
                pac->passo = 0;
                
                pthread_mutex_lock(&board->pacman_mutex);
                int result = move_pacman(board, 0, &cmd);
                
                if (result == REACHED_PORTAL) {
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
                    pthread_mutex_lock(&board->game_state_mutex);
                    board->game_over = 1;
                    pthread_mutex_unlock(&board->game_state_mutex);
                    pthread_mutex_lock(&session->session_mutex);
                    session->should_stop = 1;
                    pthread_mutex_unlock(&session->session_mutex);
                    break;
                }
                
                // Update accumulated points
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

// Initialize a board for a session
static int init_session_board(session_t* session, const char* levels_dir, int level_idx, int carry_points) {
    board_t* board = &session->board;
    
    // Initialize mutexes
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

// Session manager thread
void* session_thread(void* arg) {
    session_t* session = (session_t*)arg;
    
    int carry_points = 0;
    session->current_level = session->current_level > 0 ? session->current_level : 1;

    while (1) {
        char level_path[512];
        snprintf(level_path, sizeof(level_path), "%s/%d.lvl", server.levels_dir, session->current_level);
        if (access(level_path, F_OK) != 0) {
            break; // no more levels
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
        
        for (int i = 0; i < board->n_ghosts; i++) {
            typedef struct {
                session_t* session;
                int ghost_index;
            } ghost_arg_t;
            
            ghost_arg_t* garg = malloc(sizeof(ghost_arg_t));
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
    
    printf("Session %d: Terminated\n", session->session_id);
    
    return NULL;
}

// Accept connections from clients (registration thread)
void* accept_connections(void* arg) {
    (void)arg;
    
    // Create register pipe
    unlink(server.register_pipe_name);
    if (mkfifo(server.register_pipe_name, 0666) == -1) {
        perror("mkfifo register");
        return NULL;
    }
    
    printf("Server listening on %s\n", server.register_pipe_name);
    
    while (server.running) {
        // Open register pipe for reading (blocks until a client connects)
        int register_fd = open(server.register_pipe_name, O_RDONLY);
        if (register_fd < 0) {
            if (!server.running) break;
            perror("open register pipe");
            continue;
        }
        
        while (server.running) {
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
            
            // Find available session slot
            pthread_mutex_lock(&server.sessions_mutex);
            int session_idx = -1;
            int active_count = 0;
            
            for (int i = 0; i < MAX_SESSIONS; i++) {
                if (server.sessions[i].active) {
                    active_count++;
                } else if (session_idx == -1) {
                    session_idx = i;
                }
            }
            
            if (active_count >= server.max_games || session_idx == -1) {
                pthread_mutex_unlock(&server.sessions_mutex);
                
                // Send error response
                int notif_fd = open(notif_pipe_path, O_WRONLY);
                if (notif_fd >= 0) {
                    response_msg_t response;
                    response.op_code = OP_CODE_CONNECT;
                    response.result = 1; // Error
                    write_exact(notif_fd, &response, sizeof(response));
                    close(notif_fd);
                }
                
                fprintf(stderr, "Server full, rejecting connection\n");
                continue;
            }
            
            // Initialize session
            session_t* session = &server.sessions[session_idx];
            memset(session, 0, sizeof(session_t));
            
            session->session_id = session_idx;
            session->active = 1;
            session->should_stop = 0;
            session->advance_level = 0;
            session->current_level = 1;
            strncpy(session->req_pipe_path, req_pipe_path, MAX_PIPE_PATH_LENGTH);
            strncpy(session->notif_pipe_path, notif_pipe_path, MAX_PIPE_PATH_LENGTH);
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

int main(int argc, char* argv[]) {
    if (argc != 4) {
        fprintf(stderr, "Usage: %s <levels_dir> <max_games> <register_pipe>\n", argv[0]);
        return 1;
    }
    
    // Initialize server
    memset(&server, 0, sizeof(server));
    server.levels_dir = argv[1];
    server.max_games = atoi(argv[2]);
    server.register_pipe_name = argv[3];
    server.running = 1;
    
    if (server.max_games <= 0 || server.max_games > MAX_SESSIONS) {
        fprintf(stderr, "Invalid max_games: %d (must be 1-%d)\n", server.max_games, MAX_SESSIONS);
        return 1;
    }
    
    pthread_mutex_init(&server.sessions_mutex, NULL);
    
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
    pthread_mutex_destroy(&server.sessions_mutex);
    
    printf("Server shutdown\n");
    return 0;
}
