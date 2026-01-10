#include "board.h"
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <stdarg.h>

// Função auxiliar: procura e mata pacman em posição específica
// Usado quando fantasma colide com pacman
// Retorna DEAD_PACMAN se encontrou e matou, VALID_MOVE se não havia pacman lá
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

// Converte coordenadas (x,y) para índice linear no array 1D
// Fórmula row-major: index = y * width + x
static inline int get_board_index(board_t* board, int x, int y) {
    return y * board->width + x;
}

// Verifica se coordenadas estão dentro dos limites do tabuleiro
static inline int is_valid_position(board_t* board, int x, int y) {
    return (x >= 0 && x < board->width) && (y >= 0 && y < board->height);
}

// Sleep em milissegundos usando nanosleep (mais preciso que usleep)
void sleep_ms(int milliseconds) {
    struct timespec ts;
    ts.tv_sec = milliseconds / 1000;
    ts.tv_nsec = (milliseconds % 1000) * 1000000;
    nanosleep(&ts, NULL);
}

// Função principal de movimento do Pacman
// Processa comando, valida movimento, detecta colisões, coleta dots
// IMPORTANTE: usa locks para evitar race conditions com threads de fantasmas
int move_pacman(board_t* board, int pacman_index, command_t* command) {
    // Validação de inputs - previne crashes
    if (!board || !command) {
        return INVALID_MOVE;
    }
    if (pacman_index < 0 || pacman_index >= board->n_pacmans) {
        return INVALID_MOVE;
    }
    if (!board->pacmans[pacman_index].alive) {
        return DEAD_PACMAN;
    }

    pacman_t* pac = &board->pacmans[pacman_index];
    int new_x = pac->pos_x;
    int new_y = pac->pos_y;

    // Sistema de espera (passo): pacman fica parado por N turnos antes de agir
    // waiting decrementa a cada turno, quando chega a 0 pode se mover
    if (pac->waiting > 0) {
        pac->waiting -= 1;
        return VALID_MOVE;        
    }
    pac->waiting = pac->passo;  // Reseta contador para próximo ciclo

    char direction = command->command;

    // Comando 'R' escolhe direção aleatória entre W/S/A/D
    if (direction == 'R') {
        char directions[] = {'W', 'S', 'A', 'D'};
        direction = directions[rand() % 4];
    }

    switch (direction) {
        case 'W':
            new_y--;
            break;
        case 'S':
            new_y++;
            break;
        case 'A':
            new_x--;
            break;
        case 'D':
            new_x++;
            break;
        case 'T':
            // Comando de espera: decrementa turns_left, avança comando quando chega a 1
            if (command->turns_left == 1) {
                pac->current_move += 1;  // Próximo comando
                command->turns_left = command->turns;  // Reseta contador
            }
            else command->turns_left -= 1;
            return VALID_MOVE;
        default:
            return INVALID_MOVE;
    }

    pac->current_move+=1;  // Avança para próximo comando (cíclico com %)

    // Verifica se nova posição está dentro dos limites do tabuleiro
    if (!is_valid_position(board, new_x, new_y)) {
        return INVALID_MOVE;
    }

    int new_index = get_board_index(board, new_x, new_y);
    int old_index = get_board_index(board, pac->pos_x, pac->pos_y);
    char target_content = board->board[new_index].content;

    // Portal = vitória do nível
    // Atualiza posição e retorna código especial REACHED_PORTAL
    if (board->board[new_index].has_portal) {
        pthread_rwlock_wrlock(&board->state_lock);
        board->board[old_index].content = ' ';
        board->board[new_index].content = 'P';
        pthread_rwlock_unlock(&board->state_lock);
        return REACHED_PORTAL;
    }

    // Parede bloqueia movimento
    if (target_content == 'W') {
        return INVALID_MOVE;
    }

    // Fantasma mata pacman
    if (target_content == 'M') {
        kill_pacman(board, pacman_index);
        return DEAD_PACMAN;
    }

    // Lock positions in a fixed order to avoid lock-order inversions
    // IMPORTANTE: sempre lockar na mesma ordem (menor index primeiro)
    // para evitar deadlocks quando múltiplas threads tentam lockar 2 posições
    pthread_rwlock_wrlock(&board->state_lock);
    
    if (old_index == new_index) {
        // Mesma posição - lock apenas uma vez
        pthread_mutex_lock(&board->board[old_index].pos_mutex);
    } else {
        int first = old_index < new_index ? old_index : new_index;
        int second = old_index < new_index ? new_index : old_index;
        pthread_mutex_lock(&board->board[first].pos_mutex);
        pthread_mutex_lock(&board->board[second].pos_mutex);
    }
    
    // Coleta dot (ponto) se houver na nova posição
    // Incrementa pontos e marca dot como coletado
    if (board->board[new_index].has_dot) {
        pac->points++;
        board->board[new_index].has_dot = 0;
    }

    // Atualiza conteúdo do board: limpa posição antiga, marca nova com 'P'
    board->board[old_index].content = ' ';
    pac->pos_x = new_x;
    pac->pos_y = new_y;
    board->board[new_index].content = 'P';
    
    if (old_index == new_index) {
        pthread_mutex_unlock(&board->board[old_index].pos_mutex);
    } else {
        pthread_mutex_unlock(&board->board[new_index].pos_mutex);
        pthread_mutex_unlock(&board->board[old_index].pos_mutex);
    }
    pthread_rwlock_unlock(&board->state_lock);

    return VALID_MOVE;
}

// Move fantasma em modo "charged" (carregado)
// Comportamento: move até o fim do tabuleiro ou até colidir com parede/fantasma/portal
// Se encontrar pacman no caminho, mata e para na posição do pacman
// Retorna: VALID_MOVE, INVALID_MOVE ou DEAD_PACMAN
static int move_ghost_charged_direction(board_t* board, ghost_t* ghost, char direction, int* new_x, int* new_y) {
    int x = ghost->pos_x;
    int y = ghost->pos_y;
    *new_x = x;
    *new_y = y;
    
    switch (direction) {
        case 'W':  // Move para cima (y=0) até colidir
            if (y == 0) return INVALID_MOVE;
            *new_y = 0;  // Default: vai até o topo
            // Percorre de cima para baixo checando obstáculos
            for (int i = y - 1; i >= 0; i--) {
                int idx = get_board_index(board, x, i);
                char target_content = board->board[idx].content;
                // Para antes de parede/fantasma/portal
                if (target_content == 'W' || target_content == 'M' || board->board[idx].has_portal) {
                    *new_y = i + 1;  // Para uma casa antes
                    return VALID_MOVE;
                }
                // Mata pacman e para na posição dele
                else if (target_content == 'P') {
                    *new_y = i;
                    return find_and_kill_pacman(board, *new_x, *new_y);
                }
            }
            break;

        case 'S':
            if (y == board->height - 1) return INVALID_MOVE;
            *new_y = board->height - 1;
            for (int i = y + 1; i < board->height; i++) {
                int idx = get_board_index(board, x, i);
                char target_content = board->board[idx].content;
                if (target_content == 'W' || target_content == 'M' || board->board[idx].has_portal) {
                    *new_y = i - 1; // stop before colision
                    return VALID_MOVE;
                }
                if (target_content == 'P') {
                    *new_y = i;
                    return find_and_kill_pacman(board, *new_x, *new_y);
                }
            }
            break;

        case 'A':
            if (x == 0) return INVALID_MOVE;
            *new_x = 0;
            for (int j = x - 1; j >= 0; j--) {
                int idx = get_board_index(board, j, y);
                char target_content = board->board[idx].content;
                if (target_content == 'W' || target_content == 'M' || board->board[idx].has_portal) {
                    *new_x = j + 1; // stop before colision
                    return VALID_MOVE;
                }
                if (target_content == 'P') {
                    *new_x = j;
                    return find_and_kill_pacman(board, *new_x, *new_y);
                }
            }
            break;

        case 'D':
            if (x == board->width - 1) return INVALID_MOVE;
            *new_x = board->width - 1;
            for (int j = x + 1; j < board->width; j++) {
                int idx = get_board_index(board, j, y);
                char target_content = board->board[idx].content;
                if (target_content == 'W' || target_content == 'M' || board->board[idx].has_portal) {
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
            return INVALID_MOVE;
    }
    return VALID_MOVE;
}   

// Wrapper para movimento charged: chama direction helper e atualiza board
// Limpa flag charged após executar o movimento
int move_ghost_charged(board_t* board, int ghost_index, char direction) {
    ghost_t* ghost = &board->ghosts[ghost_index];
    int x = ghost->pos_x;
    int y = ghost->pos_y;
    int new_x = x;
    int new_y = y;

    ghost->charged = 0;  // Descarrega após usar
    int result = move_ghost_charged_direction(board, ghost, direction, &new_x, &new_y);
    if (result == INVALID_MOVE) {
        return INVALID_MOVE;
    }

    int old_index = get_board_index(board, ghost->pos_x, ghost->pos_y);
    int new_index = get_board_index(board, new_x, new_y);

    // Lock positions in fixed order to avoid lock-order inversions
    pthread_rwlock_wrlock(&board->state_lock);
    
    if (old_index == new_index) {
        pthread_mutex_lock(&board->board[old_index].pos_mutex);
    } else {
        int first = old_index < new_index ? old_index : new_index;
        int second = old_index < new_index ? new_index : old_index;
        pthread_mutex_lock(&board->board[first].pos_mutex);
        pthread_mutex_lock(&board->board[second].pos_mutex);
    }
    
    board->board[old_index].content = ' ';
    ghost->pos_x = new_x;
    ghost->pos_y = new_y;
    board->board[new_index].content = 'M';
    
    if (old_index == new_index) {
        pthread_mutex_unlock(&board->board[old_index].pos_mutex);
    } else {
        pthread_mutex_unlock(&board->board[new_index].pos_mutex);
        pthread_mutex_unlock(&board->board[old_index].pos_mutex);
    }
    pthread_rwlock_unlock(&board->state_lock);
    
    return result;
}

// Função principal de movimento do Fantasma
// Similar ao move_pacman mas com lógica de charged
// Comando 'C' carrega o fantasma para próximo movimento ser longo
int move_ghost(board_t* board, int ghost_index, command_t* command) {
    // Validação de inputs - previne crashes
    if (!board || !command) {
        return INVALID_MOVE;
    }
    if (ghost_index < 0 || ghost_index >= board->n_ghosts) {
        return INVALID_MOVE;
    }
    
    ghost_t* ghost = &board->ghosts[ghost_index];
    int new_x = ghost->pos_x;
    int new_y = ghost->pos_y;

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

    switch (direction) {
        case 'W':
            new_y--;
            break;
        case 'S':
            new_y++;
            break;
        case 'A':
            new_x--;
            break;
        case 'D':
            new_x++;
            break;
        case 'C':
            // Comando especial: carrega fantasma para próximo movimento ser longo
            ghost->current_move += 1;
            ghost->charged = 1;  // Flag indica próximo movimento é charged
            return VALID_MOVE;
        case 'T':
            if (command->turns_left == 1) {
                ghost->current_move += 1;
                command->turns_left = command->turns;
            }
            else command->turns_left -= 1;
            return VALID_MOVE;
        default:
            return INVALID_MOVE;
    }

    ghost->current_move++;
    // Se fantasma está charged, usa movimento especial longo
    if (ghost->charged)
        return move_ghost_charged(board, ghost_index, direction);

    if (!is_valid_position(board, new_x, new_y)) {
        return INVALID_MOVE;
    }

    int new_index = get_board_index(board, new_x, new_y);
    int old_index = get_board_index(board, ghost->pos_x, ghost->pos_y);
    char target_content = board->board[new_index].content;

    // Fantasma não pode atravessar parede, outro fantasma ou portal
    if (target_content == 'W' || target_content == 'M' || board->board[new_index].has_portal) {
        return INVALID_MOVE;
    }

    int result = VALID_MOVE;
    if (target_content == 'P') {
        result = find_and_kill_pacman(board, new_x, new_y);
    }

    // Lock positions in fixed order to avoid lock-order inversions
    int first = old_index < new_index ? old_index : new_index;
    int second = old_index < new_index ? new_index : old_index;

    pthread_rwlock_wrlock(&board->state_lock);
    pthread_mutex_lock(&board->board[first].pos_mutex);
    pthread_mutex_lock(&board->board[second].pos_mutex);
    
    board->board[old_index].content = ' ';
    ghost->pos_x = new_x;
    ghost->pos_y = new_y;
    board->board[new_index].content = 'M';
    
    pthread_mutex_unlock(&board->board[new_index].pos_mutex);
    pthread_mutex_unlock(&board->board[old_index].pos_mutex);
    pthread_rwlock_unlock(&board->state_lock);
    
    return result;
}

// Mata pacman: remove do board e marca como morto
void kill_pacman(board_t* board, int pacman_index) {
    pacman_t* pac = &board->pacmans[pacman_index];
    int index = pac->pos_y * board->width + pac->pos_x;

    board->board[index].content = ' ';
    pac->alive = 0;
}

// Carrega pacman inicial na posição (1,1) com pontos acumulados
// Usado para nível estático/teste
int load_pacman(board_t* board, int points) {
    board->board[1 * board->width + 1].content = 'P';
    board->pacmans[0].pos_x = 1;
    board->pacmans[0].pos_y = 1;
    board->pacmans[0].alive = 1;
    board->pacmans[0].points = points;
    return 0;
}

// Carrega fantasmas hardcoded para nível estático
// Ghost 0: move horizontalmente (8x D, 8x A)
// Ghost 1: movimento aleatório (R)
int load_ghost(board_t* board) {
    board->board[3 * board->width + 1].content = 'M';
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

// Cria nível estático hardcoded (usado para testes simples)
// Cria tabuleiro 10x5 com paredes nas bordas, dots no meio, portal em (8,4)
int load_level(board_t *board, int points) {
    board->height = 5;
    board->width = 10;
    board->tempo = 100; // 100ms para melhor resposta com threads

    board->n_ghosts = 2;
    board->n_pacmans = 1;

    board->board = calloc(board->width * board->height, sizeof(board_pos_t));
    board->pacmans = calloc(board->n_pacmans, sizeof(pacman_t));
    board->ghosts = calloc(board->n_ghosts, sizeof(ghost_t));

    sprintf(board->level_name, "Static Level");

    for (int i = 0; i < board->height; i++) {
        for (int j = 0; j < board->width; j++) {
            if (i == 0 || j == 0 || j == (board->width - 1)) {
                board->board[i * board->width + j].content = 'W';
            }
            else if (i == 4 && j == 8) {
                board->board[i * board->width + j].content = ' ';
                board->board[i * board->width + j].has_portal = 1;
            }
            else {
                board->board[i * board->width + j].content = ' ';
                board->board[i * board->width + j].has_dot = 1;
            }
        }
    }

    load_ghost(board);
    load_pacman(board, points);

    return 0;
}

// Declarações das funções do parser
board_t* parse_lvl(char* path);
int parse_pacman(pacman_t* pac, char* path, int accumulated_points);
int parse_ghost(ghost_t* ghost, char* path);

// Carrega nível completo de arquivos .lvl, .p e .m
// IMPORTANTE: inverte coordenadas (parser usa linha,coluna mas board usa x,y)
// Retorna NULL em erro, ponteiro para board alocado em sucesso
board_t* load_level_from_file(char* level_path, int accumulated_points, const char* data_folder) {
    // Validação de inputs - previne NULL pointer
    if (!level_path || !data_folder) {
        return NULL;
    }
    
    // Parse o arquivo .lvl
    board_t* board = parse_lvl(level_path);
    if (!board) {
        return NULL;
    }
    
    // Carrega o Pacman se houver arquivo especificado
    if (board->pacman_file[0] != '\0') {
        // Adiciona o data_folder ao path se necessário
        char pacman_path[1024];
        if (board->pacman_file[0] == '/') {
            snprintf(pacman_path, sizeof(pacman_path), "%s", board->pacman_file);
        } else {
            snprintf(pacman_path, sizeof(pacman_path), "%s/%s", data_folder, board->pacman_file);
        }
        
        if (parse_pacman(&board->pacmans[0], pacman_path, accumulated_points) < 0) {
            unload_level(board);
            free(board);
            return NULL;
        }
        
        // Parser retorna pos_x=linha, pos_y=coluna, mas board usa pos_x=coluna(X), pos_y=linha(Y)
        // Então invertemos aqui para corrigir
        int linha = board->pacmans[0].pos_x;
        int coluna = board->pacmans[0].pos_y;
        board->pacmans[0].pos_x = coluna;  // X = coluna (horizontal)
        board->pacmans[0].pos_y = linha;   // Y = linha (vertical)
        
        int pac_idx = linha * board->width + coluna;
        board->board[pac_idx].content = 'P';
    } else {
        // Sem arquivo PAC: Pacman com controle manual (n_moves=0)
        // Coloca em primeiro espaço livre disponível
        board->pacmans[0].alive = 1;
        board->pacmans[0].points = accumulated_points;
        board->pacmans[0].current_move = 0;
        board->pacmans[0].n_moves = 0;  // 0 = controle manual
        board->pacmans[0].passo = 0;
        board->pacmans[0].waiting = 0;
        
        // Encontra primeiro espaço vazio (não parede, não portal)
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
    
    // Carrega os ghosts
    for (int i = 0; i < board->n_ghosts; i++) {
        char ghost_path[1024];
        if (board->ghosts_files[i][0] == '/') {
            snprintf(ghost_path, sizeof(ghost_path), "%s", board->ghosts_files[i]);
        } else {
            snprintf(ghost_path, sizeof(ghost_path), "%s/%s", data_folder, board->ghosts_files[i]);
        }
        
        if (parse_ghost(&board->ghosts[i], ghost_path) < 0) {
            unload_level(board);
            free(board);
            return NULL;
        }
        
        // Parser retorna pos_x=linha, pos_y=coluna, mas board usa pos_x=coluna(X), pos_y=linha(Y)
        // Então invertemos aqui
        int linha = board->ghosts[i].pos_x;
        int coluna = board->ghosts[i].pos_y;
        board->ghosts[i].pos_x = coluna;  // X = coluna
        board->ghosts[i].pos_y = linha;   // Y = linha
        
        int ghost_idx = linha * board->width + coluna;
        board->board[ghost_idx].content = 'M';
    }
    
    return board;
}

// Libera memória alocada para arrays dinâmicos do board
// IMPORTANTE: não libera o board_t em si, apenas os arrays internos
void unload_level(board_t * board) {
    free(board->board);
    free(board->pacmans);
    free(board->ghosts);
}
