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

#define CONTINUE_PLAY 0
#define NEXT_LEVEL 1
#define QUIT_GAME 2
#define QUICKSAVE 3

void screen_refresh(board_t * game_board, int mode) {
    debug("REFRESH\n");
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
        
        if (pacman->n_moves == 0) { // user input
            command_t c;
            c.command = get_input();
            
            if (c.command == '\0') {
                sleep_ms(50); // pequeno delay para não sobrecarregar CPU
                continue;
            }
            
            c.turns = 1;
            play = &c;
            
            // Comandos especiais
            if (play->command == 'Q') {
                pthread_mutex_lock(&game_board->board_mutex);
                game_board->game_over = 1;
                game_board->game_running = 0;
                pthread_mutex_unlock(&game_board->board_mutex);
                break;
            }
            
            if (play->command == 'G') {
                // Quicksave - implementar se necessário
                continue;
            }
            
            // Move pacman com proteção de mutex
            pthread_mutex_lock(&game_board->board_mutex);
            int result = move_pacman(game_board, 0, play);
            
            if (result == REACHED_PORTAL) {
                game_board->next_level = 1;
                game_board->game_running = 0;
            } else if (result == DEAD_PACMAN) {
                game_board->game_over = 1;
                game_board->game_running = 0;
            }
            pthread_mutex_unlock(&game_board->board_mutex);
        } else {
            // movimentos pré-definidos
            pthread_mutex_lock(&game_board->board_mutex);
            play = &pacman->moves[pacman->current_move % pacman->n_moves];
            int result = move_pacman(game_board, 0, play);
            
            if (result == REACHED_PORTAL) {
                game_board->next_level = 1;
                game_board->game_running = 0;
            } else if (result == DEAD_PACMAN) {
                game_board->game_over = 1;
                game_board->game_running = 0;
            }
            pthread_mutex_unlock(&game_board->board_mutex);
            
            sleep_ms(game_board->tempo);
        }
    }
    
    return NULL;
}

// Thread dos Fantasmas
void* thread_ghosts(void* arg) {
    board_t* game_board = (board_t*)arg;
    
    while (game_board->game_running) {
        pthread_mutex_lock(&game_board->board_mutex);
        
        for (int i = 0; i < game_board->n_ghosts; i++) {
            ghost_t* ghost = &game_board->ghosts[i];
            move_ghost(game_board, i, &ghost->moves[ghost->current_move % ghost->n_moves]);
        }
        
        // Verifica se pacman ainda está vivo
        if (!game_board->pacmans[0].alive) {
            game_board->game_over = 1;
            game_board->game_running = 0;
        }
        
        pthread_mutex_unlock(&game_board->board_mutex);
        
        sleep_ms(game_board->tempo);
    }
    
    return NULL;
}

// Thread do Display - atualiza a tela periodicamente
void* thread_display(void* arg) {
    board_t* game_board = (board_t*)arg;
    
    while (game_board->game_running) {
        pthread_mutex_lock(&game_board->board_mutex);
        draw_board(game_board, DRAW_MENU);
        refresh_screen();
        pthread_mutex_unlock(&game_board->board_mutex);
        
        sleep_ms(game_board->tempo > 0 ? game_board->tempo : 100);
    }
    
    return NULL;
}

// Função auxiliar para inicializar flags do board
void init_board_threading(board_t* game_board) {
    pthread_mutex_init(&game_board->board_mutex, NULL);
    game_board->game_running = 1;
    game_board->next_level = 0;
    game_board->game_over = 0;
}

// Função auxiliar para destruir mutex
void cleanup_board_threading(board_t* game_board) {
    pthread_mutex_destroy(&game_board->board_mutex);
}

// Função para comparar strings (para qsort)
int compare_strings(const void* a, const void* b) {
    return strcmp(*(const char**)a, *(const char**)b);
}

// Função para listar arquivos .lvl na pasta data/
int list_level_files(char*** level_files) {
    DIR* dir = opendir("data");
    if (!dir) {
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
            (*level_files)[i] = (char*)malloc(512);
            snprintf((*level_files)[i], 512, "data/%s", entry->d_name);
            i++;
        }
    }
    
    closedir(dir);
    
    // Ordena alfabeticamente
    qsort(*level_files, count, sizeof(char*), compare_strings);
    
    return count;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        printf("Usage: %s <level_directory>\n", argv[0]);
        // TODO receive inputs
    }

    // Random seed for any random movements
    srand((unsigned int)time(NULL));

    open_debug_file("debug.log");

    terminal_init();
    
    int accumulated_points = 0;
    bool end_game = false;
    
    // Lista todos os arquivos .lvl da pasta data/
    char** level_files = NULL;
    int total_levels = list_level_files(&level_files);
    
    if (total_levels == 0) {
        terminal_cleanup();
        printf("Nenhum arquivo .lvl encontrado na pasta data/\n");
        close_debug_file();
        return 1;
    }
    
    debug("Encontrados %d níveis:\n", total_levels);
    for (int i = 0; i < total_levels; i++) {
        debug("  %d: %s\n", i+1, level_files[i]);
    }
    
    board_t* game_board = NULL;

    for (int current_level = 0; current_level < total_levels && !end_game; current_level++) {
        game_board = load_level_from_file(level_files[current_level], accumulated_points);
        if (!game_board) {
            debug("Erro ao carregar nível %s\n", level_files[current_level]);
            continue;  // Pula este nível e tenta o próximo
        }
        
        init_board_threading(game_board);
        
        // Desenha tela inicial
        draw_board(game_board, DRAW_MENU);
        refresh_screen();

        // Cria as threads
        pthread_t tid_pacman, tid_ghosts, tid_display;
        
        pthread_create(&tid_pacman, NULL, thread_pacman, game_board);
        pthread_create(&tid_ghosts, NULL, thread_ghosts, game_board);
        pthread_create(&tid_display, NULL, thread_display, game_board);
        
        // Aguarda todas as threads terminarem
        pthread_join(tid_pacman, NULL);
        pthread_join(tid_ghosts, NULL);
        pthread_join(tid_display, NULL);
        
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
        
        print_board(game_board);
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

    close_debug_file();

    return 0;
}
