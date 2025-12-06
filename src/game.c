#include "board.h"
#include "display.h"
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>

#define CONTINUE_PLAY 0
#define NEXT_LEVEL 1
#define QUIT_GAME 2
#define LOAD_BACKUP 3
#define CREATE_BACKUP 4

typedef struct {
    board_t* board;
    int ghost_index;
} ghost_thread_arg_t;

void* pacman_thread(void* arg) {
    board_t* game_board = (board_t*)arg;
    pacman_t* pacman = &game_board->pacmans[0];
    
    while (!game_board->game_over && !game_board->next_level) {
        command_t* play;
        
        if (pacman->n_moves == 0) {
            command_t c;
            c.command = get_input();
            
            if (c.command == '\0') {
                sleep_ms(10);
                continue;
            }
            
            c.turns = 1;
            play = &c;
        } else {
            play = &pacman->moves[pacman->current_move % pacman->n_moves];
        }
        
        pthread_mutex_lock(&game_board->mutex);
        
        debug("KEY %c\n", play->command);
        
        if (play->command == 'Q') {
            game_board->game_over = 1;
            pthread_mutex_unlock(&game_board->mutex);
            break;
        }
        
        if (play->command == 'G') {
            // Save game state using fork()
            if (game_board->save_has_been_used == 0) {
                pid_t pid = fork();
                if (pid == 0) {
                    // Child process: save the game state
                    save_game_state(game_board, "savegame.dat");
                    exit(0);
                } else if (pid > 0) {
                    // Parent process: mark save as used and continue
                    game_board->save_has_been_used = 1;
                    debug("Game saved by child process %d\n", pid);
                }
            }
            pthread_mutex_unlock(&game_board->mutex);
            continue;
        }
        
        int result = move_pacman(game_board, 0, play);
        
        if (result == REACHED_PORTAL) {
            game_board->next_level = 1;
            pthread_mutex_unlock(&game_board->mutex);
            break;
        }
        
        if (result == DEAD_PACMAN || !pacman->alive) {
            game_board->game_over = 1;
            pthread_mutex_unlock(&game_board->mutex);
            break;
        }
        
        pthread_mutex_unlock(&game_board->mutex);
        
        if (game_board->tempo != 0)
            sleep_ms(game_board->tempo);
    }
    
    return NULL;
}

void* ghost_thread(void* arg) {
    ghost_thread_arg_t* garg = (ghost_thread_arg_t*)arg;
    board_t* game_board = garg->board;
    int ghost_index = garg->ghost_index;
    ghost_t* ghost = &game_board->ghosts[ghost_index];
    
    while (!game_board->game_over && !game_board->next_level) {
        pthread_mutex_lock(&game_board->mutex);
        
        command_t* play = &ghost->moves[ghost->current_move % ghost->n_moves];
        move_ghost(game_board, ghost_index, play);
        
        pthread_mutex_unlock(&game_board->mutex);
        
        if (game_board->tempo != 0)
            sleep_ms(game_board->tempo);
    }
    
    return NULL;
}

void* display_thread(void* arg) {
    board_t* game_board = (board_t*)arg;
    
    while (!game_board->game_over && !game_board->next_level) {
        pthread_mutex_lock(&game_board->mutex);
        
        debug("REFRESH\n");
        draw_board(game_board, DRAW_MENU);
        refresh_screen();
        
        pthread_mutex_unlock(&game_board->mutex);
        
        if (game_board->tempo != 0)
            sleep_ms(game_board->tempo);
        else
            sleep_ms(50);
    }
    
    return NULL;
}

int play_board(board_t* game_board) {
    game_board->game_over = 0;
    game_board->next_level = 0;
    pthread_mutex_init(&game_board->mutex, NULL);
    
    pthread_t pacman_t;
    pthread_t display_t;
    pthread_t* ghost_threads = malloc(sizeof(pthread_t) * game_board->n_ghosts);
    ghost_thread_arg_t* ghost_args = malloc(sizeof(ghost_thread_arg_t) * game_board->n_ghosts);
    
    pthread_create(&display_t, NULL, display_thread, game_board);
    pthread_create(&pacman_t, NULL, pacman_thread, game_board);
    
    for (int i = 0; i < game_board->n_ghosts; i++) {
        ghost_args[i].board = game_board;
        ghost_args[i].ghost_index = i;
        pthread_create(&ghost_threads[i], NULL, ghost_thread, &ghost_args[i]);
    }
    
    pthread_join(pacman_t, NULL);
    
    for (int i = 0; i < game_board->n_ghosts; i++) {
        pthread_join(ghost_threads[i], NULL);
    }
    
    pthread_join(display_t, NULL);
    
    free(ghost_threads);
    free(ghost_args);
    pthread_mutex_destroy(&game_board->mutex);
    
    if (game_board->next_level)
        return NEXT_LEVEL;
    if (game_board->game_over)
        return QUIT_GAME;
    
    return CONTINUE_PLAY;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        printf("Usage: %s <level_directory>\n", argv[0]);
        printf("Example: %s data/lvl1\n", argv[0]);
        return 1;
    }

    char* level_dir = argv[1];
    char lvl_path[512];
    
    // Procura o ficheiro .lvl na pasta indicada (assume formato X.lvl)
    snprintf(lvl_path, sizeof(lvl_path), "%s/1.lvl", level_dir);

    // Random seed for any random movements
    srand((unsigned int)time(NULL));

    open_debug_file("debug.log");

    terminal_init();
    
    int accumulated_points = 0;
    bool end_game = false;
    board_t* game_board = NULL;

    // Check if there's a saved game
    if (has_saved_game("savegame.dat")) {
        clear();
        mvprintw(0, 0, "Saved game found! Press 'L' to load or any other key to start new game...");
        refresh();
        
        char choice = get_input();
        if (choice == 'L' || choice == 'l') {
            game_board = load_game_state("savegame.dat");
            if (game_board) {
                accumulated_points = game_board->pacmans[0].points;
                // Remove the save file after loading
                remove("savegame.dat");
            }
        }
    }

    while (!end_game) {
        // Load level from file if not loaded from save
        if (!game_board) {
            game_board = load_level_from_file(lvl_path, accumulated_points);
        }
        
        if (!game_board) {
            terminal_cleanup();
            close_debug_file();
            printf("Error: Failed to load level from %s\n", lvl_path);
            return 1;
        }
        
        print_board(game_board);
        draw_board(game_board, DRAW_MENU);
        refresh_screen();

        int result = play_board(game_board);

        if(result == NEXT_LEVEL) {
            pthread_mutex_lock(&game_board->mutex);
            draw_board(game_board, DRAW_WIN);
            refresh_screen();
            pthread_mutex_unlock(&game_board->mutex);
            sleep_ms(game_board->tempo);
        } else if(result == QUIT_GAME) {
            pthread_mutex_lock(&game_board->mutex);
            draw_board(game_board, DRAW_GAME_OVER);
            refresh_screen();
            pthread_mutex_unlock(&game_board->mutex);
            sleep_ms(game_board->tempo);
            end_game = true;
        }

        accumulated_points = game_board->pacmans[0].points;
        print_board(game_board);
        unload_level(game_board);
        free(game_board);
        game_board = NULL;
    }    

    terminal_cleanup();

    close_debug_file();

    return 0;
}
