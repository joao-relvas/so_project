#include "board.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdarg.h>

FILE * debugfile;

// Helper private function to find and kill pacman at specific position
static int find_and_kill_pacman(board_t* board, int new_x, int new_y) {
    for (int p = 0; p < board->n_pacmans; p++) {
        pacman_t* pac = &board->pacmans[p];
        if (pac->pos_x == new_x && pac->pos_y == new_y && pac->alive) {
            pac->alive = 0;
            kill_pacman(board, p);
            return DEAD_PACMAN;
        }
    }
    return VALID_MOVE;
}

// Helper private function for getting board position index
static inline int get_board_index(board_t* board, int x, int y) {
    return y * board->width + x;
}

// Helper private function for checking valid position
static inline int is_valid_position(board_t* board, int x, int y) {
    return (x >= 0 && x < board->width) && (y >= 0 && y < board->height); // Inside of the board boundaries
}

void sleep_ms(int milliseconds) {
    struct timespec ts;
    ts.tv_sec = milliseconds / 1000;
    ts.tv_nsec = (milliseconds % 1000) * 1000000;
    nanosleep(&ts, NULL);
}

int move_pacman(board_t* board, int pacman_index, command_t* command) {
    if (pacman_index < 0 || !board->pacmans[pacman_index].alive) {
        return DEAD_PACMAN; // Invalid or dead pacman
    }

    pacman_t* pac = &board->pacmans[pacman_index];
    int new_x = pac->pos_x;
    int new_y = pac->pos_y;

    // check passo
    if (pac->waiting > 0) {
        pac->waiting -= 1;
        return VALID_MOVE;        
    }
    pac->waiting = pac->passo;

    char direction = command->command;

    if (direction == 'R') {
        char directions[] = {'W', 'S', 'A', 'D'};
        direction = directions[rand() % 4];
    }

    // Calculate new position based on direction
    switch (direction) {
        case 'W': // Up
            new_y--;
            break;
        case 'S': // Down
            new_y++;
            break;
        case 'A': // Left
            new_x--;
            break;
        case 'D': // Right
            new_x++;
            break;
        case 'T': // Wait
            if (command->turns_left == 1) {
                pac->current_move += 1; // move on
                command->turns_left = command->turns;
            }
            else command->turns_left -= 1;
            return VALID_MOVE;
        default:
            return INVALID_MOVE; // Invalid direction
    }

    // Logic for the WASD movement
    pac->current_move+=1;

    // Check boundaries
    if (!is_valid_position(board, new_x, new_y)) {
        return INVALID_MOVE;
    }

    int new_index = get_board_index(board, new_x, new_y);
    int old_index = get_board_index(board, pac->pos_x, pac->pos_y);
    char target_content = board->board[new_index].content;

    if (board->board[new_index].has_portal) {
        board->board[old_index].content = ' ';
        board->board[new_index].content = 'P';
        return REACHED_PORTAL;
    }

    // Check for walls
    if (target_content == 'W') {
        return INVALID_MOVE;
    }

    // Check for ghosts
    if (target_content == 'M') {
        kill_pacman(board, pacman_index);
        return DEAD_PACMAN;
    }

    // Collect points
    if (board->board[new_index].has_dot) {
        pac->points++;
        board->board[new_index].has_dot = 0;
    }

    board->board[old_index].content = ' ';
    pac->pos_x = new_x;
    pac->pos_y = new_y;
    board->board[new_index].content = 'P';

    return VALID_MOVE;
}

// Helper private function for charged ghost movement in one direction
static int move_ghost_charged_direction(board_t* board, ghost_t* ghost, char direction, int* new_x, int* new_y) {
    int x = ghost->pos_x;
    int y = ghost->pos_y;
    *new_x = x;
    *new_y = y;
    
    switch (direction) {
        case 'W': // Up
            if (y == 0) return INVALID_MOVE;
            *new_y = 0; // In case there is no colision
            for (int i = y - 1; i >= 0; i--) {
                char target_content = board->board[get_board_index(board, x, i)].content;
                if (target_content == 'W' || target_content == 'M') {
                    *new_y = i + 1; // stop before colision
                    return VALID_MOVE;
                }
                else if (target_content == 'P') {
                    *new_y = i;
                    return find_and_kill_pacman(board, *new_x, *new_y);
                }
            }
            break;

        case 'S': // Down
            if (y == board->height - 1) return INVALID_MOVE;
            *new_y = board->height - 1; // In case there is no colision
            for (int i = y + 1; i < board->height; i++) {
                char target_content = board->board[get_board_index(board, x, i)].content;
                if (target_content == 'W' || target_content == 'M') {
                    *new_y = i - 1; // stop before colision
                    return VALID_MOVE;
                }
                if (target_content == 'P') {
                    *new_y = i;
                    return find_and_kill_pacman(board, *new_x, *new_y);
                }
            }
            break;

        case 'A': // Left
            if (x == 0) return INVALID_MOVE;
            *new_x = 0; // In case there is no colision
            for (int j = x - 1; j >= 0; j--) {
                char target_content = board->board[get_board_index(board, j, y)].content;
                if (target_content == 'W' || target_content == 'M') {
                    *new_x = j + 1; // stop before colision
                    return VALID_MOVE;
                }
                if (target_content == 'P') {
                    *new_x = j;
                    return find_and_kill_pacman(board, *new_x, *new_y);
                }
            }
            break;

        case 'D': // Right
            if (x == board->width - 1) return INVALID_MOVE;
            *new_x = board->width - 1; // In case there is no colision
            for (int j = x + 1; j < board->width; j++) {
                char target_content = board->board[get_board_index(board, j, y)].content;
                if (target_content == 'W' || target_content == 'M') {
                    *new_x = j - 1; // stop before colision
                    return VALID_MOVE;
                }
                if (target_content == 'P') {
                    *new_x = j;
                    return find_and_kill_pacman(board, *new_x, *new_y);
                }
            }
            break;
        default:
            debug("DEFAULT CHARGED MOVE - direction = %c\n", direction);
            return INVALID_MOVE;
    }
    return VALID_MOVE;
}   

int move_ghost_charged(board_t* board, int ghost_index, char direction) {
    ghost_t* ghost = &board->ghosts[ghost_index];
    int x = ghost->pos_x;
    int y = ghost->pos_y;
    int new_x = x;
    int new_y = y;

    ghost->charged = 0; //uncharge
    int result = move_ghost_charged_direction(board, ghost, direction, &new_x, &new_y);
    if (result == INVALID_MOVE) {
        debug("DEFAULT CHARGED MOVE - direction = %c\n", direction);
        return INVALID_MOVE;
    }

    // Get board indices
    int old_index = get_board_index(board, ghost->pos_x, ghost->pos_y);
    int new_index = get_board_index(board, new_x, new_y);

    // Update board - clear old position (restore what was there)
    board->board[old_index].content = ' '; // Or restore the dot if ghost was on one
    // Update ghost position
    ghost->pos_x = new_x;
    ghost->pos_y = new_y;
    // Update board - set new position
    board->board[new_index].content = 'M';
    return result;
}

int move_ghost(board_t* board, int ghost_index, command_t* command) {
    ghost_t* ghost = &board->ghosts[ghost_index];
    int new_x = ghost->pos_x;
    int new_y = ghost->pos_y;

    // check passo
    if (ghost->waiting > 0) {
        ghost->waiting -= 1;
        return VALID_MOVE;
    }
    ghost->waiting = ghost->passo;

    char direction = command->command;
    
    if (direction == 'R') {
        char directions[] = {'W', 'S', 'A', 'D'};
        direction = directions[rand() % 4];
    }

    // Calculate new position based on direction
    switch (direction) {
        case 'W': // Up
            new_y--;
            break;
        case 'S': // Down
            new_y++;
            break;
        case 'A': // Left
            new_x--;
            break;
        case 'D': // Right
            new_x++;
            break;
        case 'C': // Charge
            ghost->current_move += 1;
            ghost->charged = 1;
            return VALID_MOVE;
        case 'T': // Wait
            if (command->turns_left == 1) {
                ghost->current_move += 1; // move on
                command->turns_left = command->turns;
            }
            else command->turns_left -= 1;
            return VALID_MOVE;
        default:
            return INVALID_MOVE; // Invalid direction
    }

    // Logic for the WASD movement
    ghost->current_move++;
    if (ghost->charged)
        return move_ghost_charged(board, ghost_index, direction);

    // Check boundaries
    if (!is_valid_position(board, new_x, new_y)) {
        return INVALID_MOVE;
    }

    // Check board position
    int new_index = get_board_index(board, new_x, new_y);
    int old_index = get_board_index(board, ghost->pos_x, ghost->pos_y);
    char target_content = board->board[new_index].content;

    // Ghosts cannot move to portal
    if (board->board[new_index].has_portal) {
        return INVALID_MOVE;
    }

    // Check for walls and ghosts
    if (target_content == 'W' || target_content == 'M') {
        return INVALID_MOVE;
    }

    int result = VALID_MOVE;
    // Check for pacman
    if (target_content == 'P') {
        result = find_and_kill_pacman(board, new_x, new_y);
    }

    // Update board - clear old position (restore what was there)
    board->board[old_index].content = ' '; // Or restore the dot if ghost was on one

    // Update ghost position
    ghost->pos_x = new_x;
    ghost->pos_y = new_y;

    // Update board - set new position
    board->board[new_index].content = 'M';
    return result;
}

void kill_pacman(board_t* board, int pacman_index) {
    debug("Killing %d pacman\n\n", pacman_index);
    pacman_t* pac = &board->pacmans[pacman_index];
    int index = pac->pos_y * board->width + pac->pos_x;

    // Remove pacman from the board
    board->board[index].content = ' ';

    // Mark pacman as dead
    pac->alive = 0;
}

// Static Loading
int load_pacman(board_t* board, int points) {
    board->board[1 * board->width + 1].content = 'P'; // Pacman
    board->pacmans[0].pos_x = 1;
    board->pacmans[0].pos_y = 1;
    board->pacmans[0].alive = 1;
    board->pacmans[0].points = points;
    return 0;
}

// Static Loading
int load_ghost(board_t* board) {
    // Ghost 0
    board->board[3 * board->width + 1].content = 'M'; // Monster
    board->ghosts[0].pos_x = 1;
    board->ghosts[0].pos_y = 3;
    board->ghosts[0].passo = 0;
    board->ghosts[0].waiting = 0;
    board->ghosts[0].current_move = 0;
    board->ghosts[0].n_moves = 16;
    for (int i = 0; i < 8; i++) {
        board->ghosts[0].moves[i].command = 'D';
        board->ghosts[0].moves[i].turns = 1; 
    }
    for (int i = 8; i < 16; i++) {
        board->ghosts[0].moves[i].command = 'A';
        board->ghosts[0].moves[i].turns = 1; 
    }

    // Ghost 1
    board->board[2 * board->width + 4].content = 'M'; // Monster
    board->ghosts[1].pos_x = 4;
    board->ghosts[1].pos_y = 2;
    board->ghosts[1].passo = 1;
    board->ghosts[1].waiting = 1;
    board->ghosts[1].current_move = 0;
    board->ghosts[1].n_moves = 1;
    board->ghosts[1].moves[0].command = 'R'; // Random
    board->ghosts[1].moves[0].turns = 1; 
    
    return 0;
}

int load_level(board_t *board, int points) {
    // Legacy function - use load_level_from_file() instead for full .lvl parsing
    // This function uses hardcoded values for backwards compatibility
    
    load_ghost(board);
    load_pacman(board, points);

    return 0;
}

board_t* load_level_from_file(char* lvl_path, int accumulated_points) {
    board_t* board = parse_lvl(lvl_path);
    if (!board) {
        return NULL;
    }
    
    board->save_has_been_used = 0;
    snprintf(board->level_name, sizeof(board->level_name), "%s", lvl_path);
    
    // Extrai a pasta do .lvl (ex: "data/lvl1/1.lvl" -> "data/lvl1")
    char level_dir[1024] = "";
    char* last_slash = strrchr(lvl_path, '/');
    if (last_slash) {
        size_t dir_len = (size_t)(last_slash - lvl_path);
        if (dir_len < sizeof(level_dir)) {
            strncpy(level_dir, lvl_path, dir_len);
            level_dir[dir_len] = '\0';
        }
    } else {
        strcpy(level_dir, ".");
    }
    
    // Parse pacman from .p file (na mesma pasta do .lvl)
    if (board->pacman_file[0] != '\0') {
        char pacman_path[2048];
        int n = snprintf(pacman_path, sizeof(pacman_path), "%s/%s", level_dir, board->pacman_file);
        if (n > 0 && (size_t)n < sizeof(pacman_path)) {
            if (parse_pacman(&board->pacmans[0], pacman_path, accumulated_points) == 0) {
                // atualiza board com posição do pacman (substitui 'W' se necessário)
                int idx = board->pacmans[0].pos_y * board->width + board->pacmans[0].pos_x;
                board->board[idx].content = 'P';
            }
        }
    }
    
    // Parse ghosts from .m files (na mesma pasta do .lvl)
    for (int i = 0; i < board->n_ghosts && i < MAX_GHOSTS; i++) {
        if (board->ghosts_files[i][0] != '\0') {
            char ghost_path[2048];
            int n = snprintf(ghost_path, sizeof(ghost_path), "%s/%s", level_dir, board->ghosts_files[i]);
            if (n > 0 && (size_t)n < sizeof(ghost_path)) {
                if (parse_ghost(&board->ghosts[i], ghost_path) == 0) {
                    // atualiza board com posição do ghost (substitui 'W' se necessário)
                    int idx = board->ghosts[i].pos_y * board->width + board->ghosts[i].pos_x;
                    board->board[idx].content = 'M';
                }
            }
        }
    }
    
    return board;
}

void unload_level(board_t * board) {
    free(board->board);
    free(board->pacmans);
    free(board->ghosts);
}

int save_game_state(board_t* board, const char* filename) {
    FILE* file = fopen(filename, "wb");
    if (!file) {
        debug("Failed to open save file: %s\n", filename);
        return -1;
    }
    
    // Write basic board info
    fwrite(&board->width, sizeof(int), 1, file);
    fwrite(&board->height, sizeof(int), 1, file);
    fwrite(&board->tempo, sizeof(int), 1, file);
    fwrite(&board->save_has_been_used, sizeof(int), 1, file);
    
    // Write level name and files
    fwrite(board->level_name, sizeof(char), 256, file);
    fwrite(board->pacman_file, sizeof(char), 256, file);
    
    // Write board content
    int board_size = board->width * board->height;
    fwrite(board->board, sizeof(board_pos_t), board_size, file);
    
    // Write pacman info
    fwrite(&board->n_pacmans, sizeof(int), 1, file);
    for (int i = 0; i < board->n_pacmans; i++) {
        fwrite(&board->pacmans[i], sizeof(pacman_t), 1, file);
    }
    
    // Write ghost info
    fwrite(&board->n_ghosts, sizeof(int), 1, file);
    for (int i = 0; i < board->n_ghosts; i++) {
        fwrite(&board->ghosts[i], sizeof(ghost_t), 1, file);
        fwrite(board->ghosts_files[i], sizeof(char), 256, file);
    }
    
    fclose(file);
    debug("Game state saved to %s\n", filename);
    return 0;
}

board_t* load_game_state(const char* filename) {
    FILE* file = fopen(filename, "rb");
    if (!file) {
        debug("Failed to open save file: %s\n", filename);
        return NULL;
    }
    
    board_t* board = (board_t*)malloc(sizeof(board_t));
    if (!board) {
        fclose(file);
        return NULL;
    }
    
    // Read basic board info
    fread(&board->width, sizeof(int), 1, file);
    fread(&board->height, sizeof(int), 1, file);
    fread(&board->tempo, sizeof(int), 1, file);
    fread(&board->save_has_been_used, sizeof(int), 1, file);
    
    // Read level name and files
    fread(board->level_name, sizeof(char), 256, file);
    fread(board->pacman_file, sizeof(char), 256, file);
    
    // Allocate and read board content
    int board_size = board->width * board->height;
    board->board = (board_pos_t*)malloc(sizeof(board_pos_t) * board_size);
    fread(board->board, sizeof(board_pos_t), board_size, file);
    
    // Read pacman info
    fread(&board->n_pacmans, sizeof(int), 1, file);
    board->pacmans = (pacman_t*)malloc(sizeof(pacman_t) * board->n_pacmans);
    for (int i = 0; i < board->n_pacmans; i++) {
        fread(&board->pacmans[i], sizeof(pacman_t), 1, file);
    }
    
    // Read ghost info
    fread(&board->n_ghosts, sizeof(int), 1, file);
    board->ghosts = (ghost_t*)malloc(sizeof(ghost_t) * board->n_ghosts);
    for (int i = 0; i < board->n_ghosts; i++) {
        fread(&board->ghosts[i], sizeof(ghost_t), 1, file);
        fread(board->ghosts_files[i], sizeof(char), 256, file);
    }
    
    fclose(file);
    debug("Game state loaded from %s\n", filename);
    return board;
}

int has_saved_game(const char* filename) {
    FILE* file = fopen(filename, "rb");
    if (file) {
        fclose(file);
        return 1;
    }
    return 0;
}

void open_debug_file(char *filename) {
    debugfile = fopen(filename, "w");
}

void close_debug_file() {
    fclose(debugfile);
}

void debug(const char * format, ...) {
    va_list args;
    va_start(args, format);
    vfprintf(debugfile, format, args);
    va_end(args);

    fflush(debugfile);
}


void print_board(board_t *board) {
    if (!board || !board->board) {
        debug("[%d] Board is empty or not initialized.\n", getpid());
        return;
    }

    // Large buffer to accumulate the whole output
    char buffer[8192];
    size_t offset = 0;

    offset += snprintf(buffer + offset, sizeof(buffer) - offset,
                       "=== [%d] LEVEL INFO ===\n"
                       "Dimensions: %d x %d\n"
                       "Tempo: %d\n"
                       "Pacman file: %s\n",
                       getpid(), board->height, board->width, board->tempo, board->pacman_file);

    offset += snprintf(buffer + offset, sizeof(buffer) - offset,
                       "Monster files (%d):\n", board->n_ghosts);

    for (int i = 0; i < board->n_ghosts; i++) {
        offset += snprintf(buffer + offset, sizeof(buffer) - offset,
                           "  - %s\n", board->ghosts_files[i]);
    }

    offset += snprintf(buffer + offset, sizeof(buffer) - offset, "\n=== BOARD ===\n");

    for (int y = 0; y < board->height; y++) {
        for (int x = 0; x < board->width; x++) {
            int idx = y * board->width + x;
            if (offset < sizeof(buffer) - 2) {
                buffer[offset++] = board->board[idx].content;
            }
        }
        if (offset < sizeof(buffer) - 2) {
            buffer[offset++] = '\n';
        }
    }

    offset += snprintf(buffer + offset, sizeof(buffer) - offset, "==================\n");

    buffer[offset] = '\0';

    debug("%s", buffer);
}
