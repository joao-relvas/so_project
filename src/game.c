#include "board.h"
#include "display.h"
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <dirent.h>
#include <errno.h>

#define CONTINUE_PLAY 0
#define NEXT_LEVEL 1
#define QUIT_GAME 2
#define QUICKSAVE 3

void screen_refresh(board_t * game_board, int mode) {
    draw_board(game_board, mode);
    refresh_screen();
    if(game_board->tempo != 0)
        sleep_ms(game_board->tempo);       
}

// Thread do Pacman - processa entrada do usuário
void* thread_pacman(void* arg) {
    board_t* game_board = (board_t*)arg;
    
    while (game_board->game_running) {
        pacman_t* pacman = &game_board->pacmans[0];
        command_t* play;
        
        if (pacman->n_moves == 0) {
            command_t c;
            c.command = get_input();
            
            if (c.command == '\0') {
                sleep_ms(50);
                continue;
            }
            
            c.turns = 1;
            play = &c;
            
            if (play->command == 'Q') {
                pthread_mutex_lock(&game_board->game_state_mutex);
                game_board->game_over = 1;
                game_board->game_running = 0;
                pthread_mutex_unlock(&game_board->game_state_mutex);
                break;
            }
            
            if (play->command == 'G') {
                pthread_mutex_lock(&game_board->game_state_mutex);
                if (game_board->quicksave_active) {
                    pthread_mutex_unlock(&game_board->game_state_mutex);
                    continue;
                }
                game_board->quicksave_active = 1;
                game_board->game_running = 0;
                pthread_mutex_unlock(&game_board->game_state_mutex);
                break;
            }
            
            pthread_mutex_lock(&game_board->pacman_mutex);
            int result = move_pacman(game_board, 0, play);
            
            pthread_mutex_lock(&game_board->game_state_mutex);
            if (result == REACHED_PORTAL) {
                game_board->next_level = 1;
                game_board->game_running = 0;
            } else if (result == DEAD_PACMAN) {
                game_board->game_over = 1;
                game_board->game_running = 0;
            }
            pthread_mutex_unlock(&game_board->game_state_mutex);
            pthread_mutex_unlock(&game_board->pacman_mutex);
        } else {
            pthread_mutex_lock(&game_board->pacman_mutex);
            play = &pacman->moves[pacman->current_move % pacman->n_moves];
            
            pthread_mutex_lock(&game_board->game_state_mutex);
            if (play->command == 'G') {
                if (!game_board->quicksave_active) {
                    pacman->current_move++;
                    game_board->quicksave_active = 1;
                    game_board->game_running = 0;
                    pthread_mutex_unlock(&game_board->game_state_mutex);
                    pthread_mutex_unlock(&game_board->pacman_mutex);
                    break;
                }
                pacman->current_move++;
                pthread_mutex_unlock(&game_board->game_state_mutex);
                pthread_mutex_unlock(&game_board->pacman_mutex);
                sleep_ms(game_board->tempo);
                continue;
            }
            pthread_mutex_unlock(&game_board->game_state_mutex);
            
            int result = move_pacman(game_board, 0, play);
            
            pthread_mutex_lock(&game_board->game_state_mutex);
            if (result == REACHED_PORTAL) {
                game_board->next_level = 1;
                game_board->game_running = 0;
            } else if (result == DEAD_PACMAN) {
                game_board->game_over = 1;
                game_board->game_running = 0;
            }
            pthread_mutex_unlock(&game_board->game_state_mutex);
            pthread_mutex_unlock(&game_board->pacman_mutex);
            
            sleep_ms(game_board->tempo);
        }
    }
    
    return NULL;
}

typedef struct {
    board_t* game_board;
    int ghost_index;
} ghost_thread_arg_t;

void* thread_ghost_individual(void* arg) {
    ghost_thread_arg_t* ghost_arg = (ghost_thread_arg_t*)arg;
    board_t* game_board = ghost_arg->game_board;
    int ghost_index = ghost_arg->ghost_index;
    
    while (game_board->game_running) {
        pthread_mutex_lock(&game_board->ghost_mutex[ghost_index]);
        
        ghost_t* ghost = &game_board->ghosts[ghost_index];
        move_ghost(game_board, ghost_index, &ghost->moves[ghost->current_move % ghost->n_moves]);
        
        pthread_mutex_lock(&game_board->pacman_mutex);
        if (!game_board->pacmans[0].alive) {
            pthread_mutex_lock(&game_board->game_state_mutex);
            game_board->game_over = 1;
            game_board->game_running = 0;
            pthread_mutex_unlock(&game_board->game_state_mutex);
        }
        pthread_mutex_unlock(&game_board->pacman_mutex);
        
        pthread_mutex_unlock(&game_board->ghost_mutex[ghost_index]);
        
        sleep_ms(game_board->tempo);
    }
    
    return NULL;
}

void* thread_display(void* arg) {
    board_t* game_board = (board_t*)arg;
    
    while (game_board->game_running) {
        pthread_mutex_lock(&game_board->display_mutex);
        draw_board(game_board, DRAW_MENU);
        refresh_screen();
        pthread_mutex_unlock(&game_board->display_mutex);
        
        sleep_ms(game_board->tempo > 0 ? game_board->tempo : 100);
    }
    
    return NULL;
}

void init_board_threading(board_t* game_board) {
    pthread_mutex_init(&game_board->game_state_mutex, NULL);
    pthread_mutex_init(&game_board->pacman_mutex, NULL);
    pthread_mutex_init(&game_board->display_mutex, NULL);
    for (int i = 0; i < game_board->n_ghosts; i++) {
        pthread_mutex_init(&game_board->ghost_mutex[i], NULL);
    }
    // Inicializa mutexes de cada posição do board
    for (int i = 0; i < game_board->width * game_board->height; i++) {
        pthread_mutex_init(&game_board->board[i].pos_mutex, NULL);
    }
    game_board->game_running = 1;
    game_board->next_level = 0;
    game_board->game_over = 0;
    game_board->quicksave_active = 0;
}

void cleanup_board_threading(board_t* game_board) {
    pthread_mutex_destroy(&game_board->game_state_mutex);
    pthread_mutex_destroy(&game_board->pacman_mutex);
    pthread_mutex_destroy(&game_board->display_mutex);
    for (int i = 0; i < game_board->n_ghosts; i++) {
        pthread_mutex_destroy(&game_board->ghost_mutex[i]);
    }
    // Destroi mutexes de cada posição do board
    for (int i = 0; i < game_board->width * game_board->height; i++) {
        pthread_mutex_destroy(&game_board->board[i].pos_mutex);
    }
}

// Função para comparar strings (para qsort)
int compare_strings(const void* a, const void* b) {
    return strcmp(*(const char**)a, *(const char**)b);
}

// Função para listar arquivos .lvl na pasta especificada
int list_level_files(char*** level_files, const char* folder_path) {
    // Validação de inputs
    if (!level_files || !folder_path) {
        return 0;
    }
    
    DIR* dir = opendir(folder_path);
    if (!dir) {
        perror("opendir");
        return 0;
    }
    
    // Primeira passagem: contar arquivos .lvl
    struct dirent* entry;
    int count = 0;
    while ((entry = readdir(dir)) != NULL) {
        if (strstr(entry->d_name, ".lvl") != NULL) {
            count++;
        }
    }
    
    if (count == 0) {
        closedir(dir);
        return 0;
    }
    
    // Aloca array de strings
    *level_files = (char**)malloc(count * sizeof(char*));
    
    // Segunda passagem: preencher array
    rewinddir(dir);
    int i = 0;
    while ((entry = readdir(dir)) != NULL && i < count) {
        if (strstr(entry->d_name, ".lvl") != NULL) {
            (*level_files)[i] = (char*)malloc(1024);
            snprintf((*level_files)[i], 1024, "%s/%s", folder_path, entry->d_name);
            i++;
        }
    }
    
    closedir(dir);
    
    // Ordena alfabeticamente
    qsort(*level_files, count, sizeof(char*), compare_strings);
    
    return count;
}

int main(int argc, char** argv) {
    // Validação completa de inputs
    if (argc != 2) {
        fprintf(stderr, "Uso: %s <pasta_de_niveis>\n", argv[0]);
        fprintf(stderr, "Exemplo: %s data\n", argv[0]);
        return 1;
    }
    
    // Valida que o diretório existe
    DIR* test_dir = opendir(argv[1]);
    if (!test_dir) {
        fprintf(stderr, "Erro: Não foi possível abrir o diretório '%s': %s\n", 
                argv[1], strerror(errno));
        return 1;
    }
    closedir(test_dir);
    
    const char* data_folder = argv[1];

    // Random seed for any random movements
    srand((unsigned int)time(NULL));

    terminal_init();
    
    int accumulated_points = 0;
    bool end_game = false;
    
    // Lista todos os arquivos .lvl da pasta especificada
    char** level_files = NULL;
    int total_levels = list_level_files(&level_files, data_folder);
    
    if (total_levels == 0) {
        terminal_cleanup();
        fprintf(stderr, "Erro: Nenhum arquivo .lvl encontrado na pasta '%s'\n", data_folder);
        return 1;
    }
    
    board_t* game_board = NULL;

    for (int current_level = 0; current_level < total_levels && !end_game; current_level++) {
        game_board = load_level_from_file(level_files[current_level], accumulated_points, data_folder);
        if (!game_board) {
            fprintf(stderr, "Erro ao carregar nível: %s\n", level_files[current_level]);
            continue;  // Pula este nível e tenta o próximo
        }
        
        init_board_threading(game_board);
        
        // Desenha tela inicial
        draw_board(game_board, DRAW_MENU);
        refresh_screen();

        // Cria as threads - AGORA COM UMA THREAD POR FANTASMA!
        pthread_t tid_pacman, tid_display;
        pthread_t* tid_ghosts = malloc(game_board->n_ghosts * sizeof(pthread_t));
        ghost_thread_arg_t* ghost_args = malloc(game_board->n_ghosts * sizeof(ghost_thread_arg_t));
        
        // Thread do Pacman
        pthread_create(&tid_pacman, NULL, thread_pacman, game_board);
        
        // Thread individual para cada fantasma (PARALELISMO REAL!)
        for (int i = 0; i < game_board->n_ghosts; i++) {
            ghost_args[i].game_board = game_board;
            ghost_args[i].ghost_index = i;
            pthread_create(&tid_ghosts[i], NULL, thread_ghost_individual, &ghost_args[i]);
        }
        
        // Thread do Display
        pthread_create(&tid_display, NULL, thread_display, game_board);
        
        // Aguarda todas as threads terminarem
        pthread_join(tid_pacman, NULL);
        for (int i = 0; i < game_board->n_ghosts; i++) {
            pthread_join(tid_ghosts[i], NULL);
        }
        pthread_join(tid_display, NULL);
        
        free(tid_ghosts);
        free(ghost_args);
        
        // Verifica se foi acionado o quicksave
        if (game_board->quicksave_active) {
            pid_t pid = fork();
            
            if (pid < 0) {
                // Erro no fork - continua sem quicksave
                game_board->quicksave_active = 0;
                game_board->game_running = 1;
            } else if (pid == 0) {
                // FILHO - continua jogando
                game_board->quicksave_active = 0; // Filho não pode criar outro quicksave
                game_board->game_running = 1;
                init_board_threading(game_board);
                
                // Recria as threads no filho
                pthread_t tid_pacman_child, tid_display_child;
                pthread_t* tid_ghosts_child = malloc(game_board->n_ghosts * sizeof(pthread_t));
                ghost_thread_arg_t* ghost_args_child = malloc(game_board->n_ghosts * sizeof(ghost_thread_arg_t));
                
                pthread_create(&tid_pacman_child, NULL, thread_pacman, game_board);
                for (int i = 0; i < game_board->n_ghosts; i++) {
                    ghost_args_child[i].game_board = game_board;
                    ghost_args_child[i].ghost_index = i;
                    pthread_create(&tid_ghosts_child[i], NULL, thread_ghost_individual, &ghost_args_child[i]);
                }
                pthread_create(&tid_display_child, NULL, thread_display, game_board);
                
                // Aguarda threads do filho
                pthread_join(tid_pacman_child, NULL);
                for (int i = 0; i < game_board->n_ghosts; i++) {
                    pthread_join(tid_ghosts_child[i], NULL);
                }
                pthread_join(tid_display_child, NULL);
                
                free(tid_ghosts_child);
                free(ghost_args_child);
                
                // Se o filho morreu, limpa e sai
                cleanup_board_threading(game_board);
                unload_level(game_board);
                free(game_board);
                
                // Libera memória dos arquivos de nível
                for (int i = 0; i < total_levels; i++) {
                    free(level_files[i]);
                }
                free(level_files);
                
                terminal_cleanup();
                exit(0); // Filho termina aqui
            } else {
                // PAI - espera o filho terminar
                int status;
                waitpid(pid, &status, 0);
                
                // Restaura o terminal após o filho terminar
                terminal_cleanup();
                terminal_init();
                
                // Quando o filho morre, o pai volta ao estado do quicksave
                game_board->quicksave_active = 0;
                game_board->game_running = 1;
                
                // Reinicia as threads no pai (voltando ao ponto do quicksave)
                init_board_threading(game_board);
                
                // Redesenha o board antes de recomeçar
                draw_board(game_board, DRAW_MENU);
                refresh_screen();
                
                pthread_t* tid_ghosts_parent = malloc(game_board->n_ghosts * sizeof(pthread_t));
                ghost_thread_arg_t* ghost_args_parent = malloc(game_board->n_ghosts * sizeof(ghost_thread_arg_t));
                
                pthread_create(&tid_pacman, NULL, thread_pacman, game_board);
                for (int i = 0; i < game_board->n_ghosts; i++) {
                    ghost_args_parent[i].game_board = game_board;
                    ghost_args_parent[i].ghost_index = i;
                    pthread_create(&tid_ghosts_parent[i], NULL, thread_ghost_individual, &ghost_args_parent[i]);
                }
                pthread_create(&tid_display, NULL, thread_display, game_board);
                
                pthread_join(tid_pacman, NULL);
                for (int i = 0; i < game_board->n_ghosts; i++) {
                    pthread_join(tid_ghosts_parent[i], NULL);
                }
                pthread_join(tid_display, NULL);
                
                free(tid_ghosts_parent);
                free(ghost_args_parent);
            }
        }
        
        // Verifica resultado
        if (game_board->next_level) {
            draw_board(game_board, DRAW_WIN);
            refresh_screen();
            sleep_ms(1000);  // Pausa para mostrar vitória
            accumulated_points = game_board->pacmans[0].points;
            // Continua para o próximo nível no loop
        } else if (game_board->game_over) {
            draw_board(game_board, DRAW_GAME_OVER);
            refresh_screen();
            sleep_ms(2000);
            end_game = true;
        }
        
        cleanup_board_threading(game_board);
        unload_level(game_board);
        free(game_board);
    }
    
    // Se completou todos os níveis sem game over
    if (!end_game && total_levels > 0) {
        clear();
        attron(COLOR_PAIR(5) | A_BOLD);
        mvprintw(10, 10, "=================================");
        mvprintw(11, 10, "   PARABENS! VOCE VENCEU!      ");
        mvprintw(12, 10, "   Completou todos os niveis!   ");
        mvprintw(13, 10, "   Pontos totais: %d           ", accumulated_points);
        mvprintw(14, 10, "=================================");
        attroff(COLOR_PAIR(5) | A_BOLD);
        refresh_screen();
        sleep_ms(3000);
    }
    
    // Libera memória dos nomes dos arquivos
    for (int i = 0; i < total_levels; i++) {
        free(level_files[i]);
    }
    free(level_files);

    terminal_cleanup();

    return 0;
}
