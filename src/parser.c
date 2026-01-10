#include "board.h"
#include "display.h"

#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>

// Garante que array dinâmico de lines tem capacidade suficiente
// Dobra capacidade quando necessário (crescimento exponencial = eficiente)
// Retorna 0 em sucesso, -1 em erro de alocação
int ensure_capacity(char ***lines_p, size_t *lines_cap_p, size_t lines_count) {
    size_t cap = *lines_cap_p;
    if (lines_count + 1 >= cap) {
        size_t new_cap = cap ? cap * 2 : 8;
        char **tmp = realloc(*lines_p, (new_cap + 1) * sizeof(char*));
        if (!tmp) return -1;
        *lines_p = tmp;
        *lines_cap_p = new_cap;
    }
    return 0;
}

// Lê arquivo linha por linha e retorna array de strings
// Retorna: array de strings terminado em NULL, ou NULL em erro
// IMPORTANTE: caller deve dar free em cada string E no array
char** read_file(char* path) {
    // Validação de input - previne crashes
    if (!path || path[0] == '\0') {
        fprintf(stderr, "Erro: Caminho de arquivo inválido\n");
        return NULL;
    }
    
    int fd, pos = 0;
    char buffer[1024], line[1024];  // Buffers temporários para leitura
    size_t bytes_read, lines_count = 0, lines_cap = 0;
    char** lines = NULL;

    fd = open(path, O_RDONLY);
    if (fd < 0) { 
        perror("open");
        fprintf(stderr, "Erro ao abrir arquivo: %s\n", path);
        return NULL;
    }
 
    // Lê arquivo em chunks de 1024 bytes
    while((bytes_read = read(fd, buffer, sizeof(buffer) - 1)) > 0) {
        for (size_t i = 0; i < bytes_read; i++) {
            if (buffer[i] == '\n') {
                // Fim de linha: adiciona ao array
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
            else {
                if ((size_t)pos < sizeof(line) - 1) {
                    line[pos++] = buffer[i];
                }
                // else: linha muito longa, descarta caracteres extras silenciosamente
            }
        }
    }
    
    if (pos > 0) {
        if ((size_t)pos >= sizeof(line)) {
            pos = sizeof(line) - 1;
        }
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
    
    close(fd);
    if (lines) lines[lines_count] = NULL;
    return lines;
}

// Faz parse de arquivo .p (pacman) e preenche estrutura pacman_t
// Formato: PASSO N, POS x y, seguido de comandos (W/A/S/D/R/C/G/T N)
// accumulated_points: pontos carregados de níveis anteriores
// Retorna 0 em sucesso, -1 em erro
int parse_pacman(pacman_t* pac, char* path, int accumulated_points) {
    // Validação de inputs - previne NULL pointer e valores inválidos
    if (!pac || !path) {
        fprintf(stderr, "Erro: Parâmetros inválidos em parse_pacman\n");
        return -1;
    }
    if (accumulated_points < 0) {
        fprintf(stderr, "Aviso: Pontos acumulados negativos\n");
        accumulated_points = 0;
    }
    
    char** lines = read_file(path);
    if (!lines) return -1;

    // Inicializa campos do pacman com valores padrão
    pac->alive = 1;
    pac->points = accumulated_points;  // Mantém pontos de níveis anteriores
    pac->current_move = 0;  // Começa no primeiro comando
    pac->n_moves = 0;       // 0 = controle manual, >0 = automático
    pac->passo = 0;         // Delay inicial
    pac->waiting = 0;

    size_t i = 0;
    while (lines[i]) {
        char* line = lines[i];
        
        if (line[0] == '\0' || line[0] == '#') {
            i++;
            continue;
        }

        if (strncmp(line, "PASSO", 5) == 0) {
            // PASSO N: espera N turnos antes de começar
            sscanf(line, "%*s %d", &pac->passo);
            pac->waiting = pac->passo;
        }
        else if (strncmp(line, "POS", 3) == 0) {
            // POS x y: posição inicial (NOTA: x=linha, y=coluna no arquivo)
            sscanf(line, "%*s %d %d", &pac->pos_x, &pac->pos_y);
        }
        else if (pac->n_moves < MAX_MOVES) {
            char cmd = line[0];
            // Validação de comandos: apenas aceita W/A/S/D/R/C/G/T
            if (cmd == 'W' || cmd == 'A' || cmd == 'S' || cmd == 'D' || cmd == 'R' || cmd == 'C' || cmd == 'G') {
                pac->moves[pac->n_moves].command = cmd;
                pac->moves[pac->n_moves].turns = 1;
                pac->moves[pac->n_moves].turns_left = 1;
                pac->n_moves++;
            }
            else if (cmd == 'T') {
                int turns;
                if (sscanf(line, "T %d", &turns) == 1) {
                    if (turns <= 0 || turns > 1000) {
                        fprintf(stderr, "Aviso: Valor de turns inválido em %s: %d\n", path, turns);
                        i++;
                        continue;
                    }
                    pac->moves[pac->n_moves].command = 'T';
                    pac->moves[pac->n_moves].turns = turns;
                    pac->moves[pac->n_moves].turns_left = turns;
                    pac->n_moves++;
                }
            }
            else {
                fprintf(stderr, "Aviso: Comando desconhecido ignorado em %s: %c\n", path, cmd);
            }
        } else {
            fprintf(stderr, "Aviso: Número máximo de movimentos atingido em %s\n", path);
        }

        i++;
    }

    for (size_t k = 0; lines[k]; k++) free(lines[k]);
    free(lines);
    return 0;
}

// Faz parse de arquivo .m (monster/ghost) e preenche estrutura ghost_t
// Formato similar ao .p mas sem pontos: PASSO N, POS x y, comandos (W/A/S/D/R/C/T N)
// Retorna 0 em sucesso, -1 em erro
int parse_ghost(ghost_t* ghost, char* path) {
    // Validação de inputs - previne NULL pointer
    if (!ghost || !path) {
        fprintf(stderr, "Erro: Parâmetros inválidos em parse_ghost\n");
        return -1;
    }
    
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
            // Validação de comandos
            if (cmd == 'W' || cmd == 'A' || cmd == 'S' || cmd == 'D' || cmd == 'R' || cmd == 'C') {
                ghost->moves[ghost->n_moves].command = cmd;
                ghost->moves[ghost->n_moves].turns = 1;
                ghost->moves[ghost->n_moves].turns_left = 1;
                ghost->n_moves++;
            }
            else if (cmd == 'T') {
                int turns;
                if (sscanf(line, "T %d", &turns) == 1) {
                    if (turns <= 0 || turns > 1000) {
                        fprintf(stderr, "Aviso: Valor de turns inválido em %s: %d\n", path, turns);
                        i++;
                        continue;
                    }
                    ghost->moves[ghost->n_moves].command = 'T';
                    ghost->moves[ghost->n_moves].turns = turns;
                    ghost->moves[ghost->n_moves].turns_left = turns;
                    ghost->n_moves++;
                }
            }
            else {
                fprintf(stderr, "Aviso: Comando desconhecido ignorado em %s: %c\n", path, cmd);
            }
        } else {
            fprintf(stderr, "Aviso: Número máximo de movimentos atingido em %s\n", path);
        }

        i++;
    }

    for (size_t k = 0; lines[k]; k++) free(lines[k]);
    free(lines);
    return 0;
}

// Faz parse de arquivo .lvl (nível) e cria board_t
// Formato: DIM width height, TEMPO ms, PAC arquivo.p, MON arq1.m arq2.m ...
// Seguido pela matriz do tabuleiro (X=parede, o=dot, @=portal)
// Retorna: ponteiro para board alocado, ou NULL em erro
board_t* parse_lvl(char* path) {
    // Validação de input - previne crashes
    if (!path || path[0] == '\0') {
        fprintf(stderr, "Erro: Caminho de arquivo inválido em parse_lvl\n");
        return NULL;
    }
    
    char** lines = read_file(path);
    if (!lines) return NULL;

    board_t* board = (board_t*)calloc(1, sizeof(board_t));
    if (!board) {
        for (size_t k = 0; lines[k]; k++) free(lines[k]);
        free(lines);
        return NULL;
    }

    size_t i = 0;
    int board_start_line = -1;  // Linha onde começa a matriz do tabuleiro

    // Primeira passagem: lê metadados (DIM, TEMPO, PAC, MON)
    while (lines[i]) {
        char* line = lines[i];
        
        // Ignora vazias e comentários
        if (line[0] == '\0' || line[0] == '#') {
            i++;
            continue;
        }

        if (strncmp(line, "DIM", 3) == 0) {
            // DIM width height: dimensões do tabuleiro
            sscanf(line, "%*s %d %d", &board->width, &board->height);
        }
        else if (strncmp(line, "TEMPO", 5) == 0) {
            // TEMPO ms: milissegundos por jogada
            sscanf(line, "%*s %d", &board->tempo);
        }
        else if (strncmp(line, "PAC", 3) == 0) {
            // PAC arquivo.p: arquivo de movimentos do pacman
            sscanf(line, "%*s %s", board->pacman_file);
        }
        else if (strncmp(line, "MON", 3) == 0) {
            // MON arq1.m arq2.m ...: arquivos de movimentos dos fantasmas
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
            // Começa a matriz do tabuleiro (X/o/@ são caracteres válidos)
            board_start_line = i;
            break;  // Termina primeira passagem
        }

        i++;
    }

    if (board->width <= 0 || board->height <= 0) {
        fprintf(stderr, "Erro: Dimensões inválidas no arquivo %s (width=%d, height=%d)\n", 
                path, board->width, board->height);
        free(board);
        for (size_t k = 0; lines[k]; k++) free(lines[k]);
        free(lines);
        return NULL;
    }
    
    // Validação adicional de limites
    if (board->width > 200 || board->height > 200) {
        fprintf(stderr, "Erro: Dimensões muito grandes em %s (max 200x200)\n", path);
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

    // Segunda passagem: lê a matriz do tabuleiro
    // Converte caracteres do arquivo para representação interna
    if (board_start_line >= 0) {
        int row = 0;
        for (size_t j = board_start_line; lines[j] && row < board->height; j++, row++) {
            char *line = lines[j];
            for (int col = 0; col < board->width && line[col] != '\0'; col++) {
                int idx = row * board->width + col;
                char c = line[col];
                
                // Converte caracteres do arquivo para representação interna:
                // X -> 'W' (wall), o -> ' ' com has_dot=1, @ -> ' ' com has_portal=1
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

// Wrapper functions for server compatibility
int read_level(board_t* board, char* filename, char* dirname) {
    if (!board || !filename || !dirname) {
        return -1;
    }
    
    board_t* loaded = parse_lvl(filename);
    if (!loaded) {
        return -1;
    }
    
    // Copy loaded board to the provided board structure
    *board = *loaded;
    
    // Don't free the board itself, just the container
    free(loaded);
    
    // Store the dirname for later use
    strncpy(board->level_name, dirname, sizeof(board->level_name) - 1);
    
    return 0;
}

int read_pacman(board_t* board, int points) {
    if (!board || !board->pacmans) {
        return -1;
    }
    
    // If pacman_file is specified, load from file
    if (board->pacman_file[0] != '\0') {
        char pacman_path[1024];
        
        if (board->pacman_file[0] == '/') {
            snprintf(pacman_path, sizeof(pacman_path), "%s", board->pacman_file);
        } else {
            snprintf(pacman_path, sizeof(pacman_path), "%s/%s", board->level_name, board->pacman_file);
        }
        
        if (parse_pacman(&board->pacmans[0], pacman_path, points) < 0) {
            return -1;
        }
        
        // Swap coordinates (parser uses row,col; board uses x,y)
        int linha = board->pacmans[0].pos_x;
        int coluna = board->pacmans[0].pos_y;
        board->pacmans[0].pos_x = coluna;
        board->pacmans[0].pos_y = linha;
        
        int pac_idx = linha * board->width + coluna;
        board->board[pac_idx].content = 'P';
    } else {
        // Manual control - place pacman in first free space
        board->pacmans[0].alive = 1;
        board->pacmans[0].points = points;
        board->pacmans[0].current_move = 0;
        board->pacmans[0].n_moves = 0;
        board->pacmans[0].passo = 0;
        board->pacmans[0].waiting = 0;
        
        int found = 0;
        for (int y = 0; y < board->height && !found; y++) {
            for (int x = 0; x < board->width && !found; x++) {
                int idx = y * board->width + x;
                if (board->board[idx].content == ' ' && !board->board[idx].has_portal) {
                    board->pacmans[0].pos_x = x;
                    board->pacmans[0].pos_y = y;
                    board->board[idx].content = 'P';
                    found = 1;
                }
            }
        }
    }
    
    return 0;
}

int read_ghosts(board_t* board) {
    if (!board || !board->ghosts) {
        return -1;
    }
    
    for (int i = 0; i < board->n_ghosts; i++) {
        char ghost_path[1024];
        
        if (board->ghosts_files[i][0] == '/') {
            snprintf(ghost_path, sizeof(ghost_path), "%s", board->ghosts_files[i]);
        } else {
            snprintf(ghost_path, sizeof(ghost_path), "%s/%s", board->level_name, board->ghosts_files[i]);
        }
        
        if (parse_ghost(&board->ghosts[i], ghost_path) < 0) {
            return -1;
        }
        
        // Swap coordinates (parser uses row,col; board uses x,y)
        int linha = board->ghosts[i].pos_x;
        int coluna = board->ghosts[i].pos_y;
        board->ghosts[i].pos_x = coluna;
        board->ghosts[i].pos_y = linha;
        
        int ghost_idx = linha * board->width + coluna;
        board->board[ghost_idx].content = 'M';
    }
    
    return 0;
}