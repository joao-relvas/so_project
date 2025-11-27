#include "board.h"
#include "display.h"

#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>   // para open()
#include <stdlib.h>  // para exit()

int ensure_capacity(char ***lines_p, size_t *lines_cap_p, size_t lines_count) {
    size_t cap = *lines_cap_p;
    if (lines_count + 1 >= cap) { /* +1 se quer reservar lugar pro NULL terminador */
        size_t new_cap = cap ? cap * 2 : 8;
        char **tmp = realloc(*lines_p, (new_cap + 1) * sizeof(char*));
        if (!tmp) return -1;
        *lines_p = tmp;
        *lines_cap_p = new_cap;
    }
    return 0;
}

char** read_file(char* path) {
    int fd, pos = 0;
    char buffer[1024], line[1024];
    size_t bytes_read, lines_count = 0, lines_cap = 0;
    char** lines = NULL;

    fd = open(path, O_RDONLY);
    if (fd < 0) { perror("open"); return NULL; }
 
    while((bytes_read = read(fd, buffer, sizeof(buffer) - 1)) > 0) {
        for (size_t i = 0; i < bytes_read; i++) {
            if (buffer[i] == '\n') {
                line[pos] = '\0';
                if (ensure_capacity(&lines, &lines_cap, lines_count) < 0) {
                    perror("realloc");
                    for (size_t j = 0; j < lines_count; j++) free(lines[j]);
                    free(lines);
                    close(fd);
                    return NULL;
                }
                lines[lines_count++] = strdup(line);
                pos = 0;
            }
            else
                line[pos++] = buffer[i];
        }

        // se o arquivo não terminar com '\n', adiciona a última linha
        if (pos > 0) {
            line[pos] = '\0';
            if (ensure_capacity(&lines, &lines_cap, lines_count) < 0) {
                perror("realloc");
                for (size_t j = 0; j < lines_count; j++) 
                    free(lines[j]);
                free(lines);
                close(fd);
                return NULL;
            }
            lines[lines_count++] = strdup(line);
        }
    }
    if (lines) lines[lines_count] = NULL;
    return lines;
}

// Parse pacman from .p file
int parse_pacman(pacman_t* pac, char* path, int accumulated_points) {
    char** lines = read_file(path);
    if (!lines) return -1;

    pac->alive = 1;
    pac->points = accumulated_points;
    pac->current_move = 0;
    pac->n_moves = 0;
    pac->passo = 0;
    pac->waiting = 0;

    size_t i = 0;
    while (lines[i]) {
        char* line = lines[i];
        
        if (line[0] == '\0' || line[0] == '#') {
            i++;
            continue;
        }

        if (strncmp(line, "PASSO", 5) == 0) {
            sscanf(line, "%*s %d", &pac->passo);
            pac->waiting = pac->passo;
        }
        else if (strncmp(line, "POS", 3) == 0) {
            sscanf(line, "%*s %d %d", &pac->pos_x, &pac->pos_y);
        }
        else if (pac->n_moves < MAX_MOVES) {
            // comandos: W, A, S, D, R, C, T
            char cmd = line[0];
            if (cmd == 'W' || cmd == 'A' || cmd == 'S' || cmd == 'D' || cmd == 'R' || cmd == 'C') {
                pac->moves[pac->n_moves].command = cmd;
                pac->moves[pac->n_moves].turns = 1;
                pac->moves[pac->n_moves].turns_left = 1;
                pac->n_moves++;
            }
            else if (cmd == 'T') {
                int turns;
                if (sscanf(line, "T %d", &turns) == 1) {
                    pac->moves[pac->n_moves].command = 'T';
                    pac->moves[pac->n_moves].turns = turns;
                    pac->moves[pac->n_moves].turns_left = turns;
                    pac->n_moves++;
                }
            }
        }

        i++;
    }

    for (size_t k = 0; lines[k]; k++) free(lines[k]);
    free(lines);
    return 0;
}

// Parse ghost/monster from .m file
int parse_ghost(ghost_t* ghost, char* path) {
    char** lines = read_file(path);
    if (!lines) return -1;

    ghost->current_move = 0;
    ghost->n_moves = 0;
    ghost->passo = 0;
    ghost->waiting = 0;
    ghost->charged = 0;

    size_t i = 0;
    while (lines[i]) {
        char* line = lines[i];
        
        if (line[0] == '\0' || line[0] == '#') {
            i++;
            continue;
        }

        if (strncmp(line, "PASSO", 5) == 0) {
            sscanf(line, "%*s %d", &ghost->passo);
            ghost->waiting = ghost->passo;
        }
        else if (strncmp(line, "POS", 3) == 0) {
            sscanf(line, "%*s %d %d", &ghost->pos_x, &ghost->pos_y);
        }
        else if (ghost->n_moves < MAX_MOVES) {
            char cmd = line[0];
            if (cmd == 'W' || cmd == 'A' || cmd == 'S' || cmd == 'D' || cmd == 'R' || cmd == 'C') {
                ghost->moves[ghost->n_moves].command = cmd;
                ghost->moves[ghost->n_moves].turns = 1;
                ghost->moves[ghost->n_moves].turns_left = 1;
                ghost->n_moves++;
            }
            else if (cmd == 'T') {
                int turns;
                if (sscanf(line, "T %d", &turns) == 1) {
                    ghost->moves[ghost->n_moves].command = 'T';
                    ghost->moves[ghost->n_moves].turns = turns;
                    ghost->moves[ghost->n_moves].turns_left = turns;
                    ghost->n_moves++;
                }
            }
        }

        i++;
    }

    for (size_t k = 0; lines[k]; k++) free(lines[k]);
    free(lines);
    return 0;
}

board_t* parse_lvl(char* path) {
    char** lines = read_file(path);
    if (!lines) return NULL;

    board_t* board = (board_t*)calloc(1, sizeof(board_t));
    if (!board) {
        for (size_t k = 0; lines[k]; k++) free(lines[k]);
        free(lines);
        return NULL;
    }

    size_t i = 0;
    int board_start_line = -1;

    // primeira passagem: ler metadados
    while (lines[i]) {
        char* line = lines[i];
        
        if (line[0] == '\0' || line[0] == '#') {
            i++;
            continue;
        }

        if (strncmp(line, "DIM", 3) == 0) {
            sscanf(line, "%*s %d %d", &board->width, &board->height);
        }
        else if (strncmp(line, "TEMPO", 5) == 0) {
            sscanf(line, "%*s %d", &board->tempo);
        }
        else if (strncmp(line, "PAC", 3) == 0) {
            sscanf(line, "%*s %s", board->pacman_file);
        }
        else if (strncmp(line, "MON", 3) == 0) {
            char *p = line + 3;
            board->n_ghosts = 0;
            while (*p && board->n_ghosts < MAX_GHOSTS) {
                p += strspn(p, " \t");
                if (*p == '\0') break;
                size_t len = strcspn(p, " \t");
                if (len > 0 && len < 256) {
                    strncpy(board->ghosts_files[board->n_ghosts], p, len);
                    board->ghosts_files[board->n_ghosts][len] = '\0';
                    board->n_ghosts++;
                }
                p += len;
            }
        }
        else if (line[0] == 'X' || line[0] == 'o' || line[0] == '@') {
            board_start_line = i;
            break;
        }

        i++;
    }

    if (board->width <= 0 || board->height <= 0) {
        free(board);
        for (size_t k = 0; lines[k]; k++) free(lines[k]);
        free(lines);
        return NULL;
    }

    board->board = (board_pos_t*)calloc(board->width * board->height, sizeof(board_pos_t));
    board->n_pacmans = 1;
    board->pacmans = (pacman_t*)calloc(board->n_pacmans, sizeof(pacman_t));
    
    if (board->n_ghosts > 0) {
        board->ghosts = (ghost_t*)calloc(board->n_ghosts, sizeof(ghost_t));
    }

    // segunda passagem: ler a matriz do board
    if (board_start_line >= 0) {
        int row = 0;
        for (size_t j = board_start_line; lines[j] && row < board->height; j++, row++) {
            char *line = lines[j];
            for (int col = 0; col < board->width && line[col] != '\0'; col++) {
                int idx = row * board->width + col;
                char c = line[col];
                
                switch (c) {
                    case 'X':
                        board->board[idx].content = 'W';
                        board->board[idx].has_dot = 0;
                        board->board[idx].has_portal = 0;
                        break;
                    case 'o':
                        board->board[idx].content = ' ';
                        board->board[idx].has_dot = 1;
                        board->board[idx].has_portal = 0;
                        break;
                    case '@':
                        board->board[idx].content = ' ';
                        board->board[idx].has_dot = 0;
                        board->board[idx].has_portal = 1;
                        break;
                    default:
                        board->board[idx].content = ' ';
                        board->board[idx].has_dot = 0;
                        board->board[idx].has_portal = 0;
                        break;
                }
            }
        }
    }

    for (size_t k = 0; lines[k]; k++) free(lines[k]);
    free(lines);

    return board;
}

int parse(char* path) {
    char *extension = strchr(path, '.');
    if (extension != NULL && *(extension + 1) != '\0')
        switch (extension[0]) {
            case 'l':
                if (strcmp(extension, "lvl") == 0) {
                    parse_lvl(path);
                }

        } 
        

    return 0;
}