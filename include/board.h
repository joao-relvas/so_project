#ifndef BOARD_H
#define BOARD_H

// Limites do jogo - ajustar se precisar mais movimentos/níveis/fantasmas
#define MAX_MOVES 20
#define MAX_LEVELS 20
#define MAX_FILENAME 256
#define MAX_GHOSTS 25

#include <pthread.h>

// Códigos de retorno das funções de movimento
// Usados para determinar o que aconteceu após mover pacman/fantasma
typedef enum {
    REACHED_PORTAL = 1,  // Pacman chegou ao portal (next level)
    VALID_MOVE = 0,      // Movimento válido (nada especial)
    INVALID_MOVE = -1,   // Movimento bloqueado (parede/limite)
    DEAD_PACMAN = -2,    // Pacman foi morto (fantasma colidiu)
} move_t;

// Estrutura para um comando/movimento
// command: W/A/S/D (direções), R (random), T (wait), C (charge para fantasma), G (quicksave)
// turns: quantas jogadas este comando dura (usado com T)
// turns_left: contador decrescente de turnos restantes
typedef struct {
    char command;
    int turns;
    int turns_left;
} command_t;

// Estrutura do Pacman
typedef struct {
    int pos_x, pos_y;  // Posição atual no tabuleiro (x=coluna, y=linha)
    int alive;         // 1 se vivo, 0 se morto
    int points;        // Pontos coletados (dots comidos)
    int passo;         // Delay inicial antes de começar a se mover
    command_t moves[MAX_MOVES];  // Array de movimentos predefinidos (ou vazio se manual)
    int current_move;  // Índice do próximo movimento a executar (cíclico com %)
    int n_moves;       // Total de movimentos no array (0 = controle manual)
    int waiting;       // Contador de turnos restantes para esperar
} pacman_t;

// Estrutura do Fantasma (similar ao Pacman mas com 'charged')
typedef struct {
    int pos_x, pos_y;  // Posição atual
    int passo;         // Delay inicial
    command_t moves[MAX_MOVES];  // Movimentos predefinidos
    int n_moves;       // Total de movimentos
    int current_move;  // Índice atual (cíclico)
    int waiting;       // Contador de espera
    int charged;       // 1 se carregado (movimento especial longo), 0 normal
} ghost_t;

// Estrutura de uma posição individual do tabuleiro
typedef struct {
    char content;      // 'P'=pacman, 'M'=monster, 'W'=wall, ' '=empty
    int has_dot;       // 1 se tem ponto para coletar, 0 se já foi comido
    int has_portal;    // 1 se é o portal de saída do nível
    pthread_mutex_t lock;       // Mutex para sincronização (legacy)
    pthread_mutex_t pos_mutex;  // Mutex para proteger esta posição específica
} board_pos_t;

// Estrutura principal do tabuleiro - contém todo o estado do jogo
typedef struct {
    int width, height;  // Dimensões do tabuleiro
    board_pos_t* board; // Array 1D representando matriz (acesso: y*width + x)
    int n_pacmans;      // Número de pacmans (geralmente 1)
    pacman_t* pacmans;  // Array dinâmico de pacmans
    int n_ghosts;       // Número de fantasmas
    ghost_t* ghosts;    // Array dinâmico de fantasmas
    char level_name[256];     // Nome do nível (para display)
    char pacman_file[256];    // Caminho do arquivo .p com movimentos do pacman
    char ghosts_files[MAX_GHOSTS][256]; // Caminhos dos arquivos .m dos fantasmas
    int tempo;          // Duração de cada jogada em milissegundos
    pthread_rwlock_t state_lock;  // RWLock para leitura/escrita do estado global
    
    // Flags de estado do jogo - protegidas por game_state_mutex
    int game_running;   // 1 se threads devem continuar, 0 para parar
    int game_over;      // 1 se pacman morreu
    int next_level;     // 1 se deve avançar para próximo nível
    int quicksave_active; // 1 se quicksave (fork) foi ativado
    int victory;        // 1 se atingiu portal (vitória do nível)
    int accumulated_points;  // Pontos totais acumulados entre níveis
    
    // Mutexes para sincronização entre threads
    pthread_mutex_t game_state_mutex;  // Protege flags de estado acima
    pthread_mutex_t pacman_mutex;      // Protege operações no pacman
    pthread_mutex_t display_mutex;     // Protege desenho na tela
    pthread_mutex_t ghost_mutex[MAX_GHOSTS]; // Um mutex por fantasma (paralelismo)
} board_t;

// Move o pacman baseado no comando
// Retorna: VALID_MOVE, INVALID_MOVE, REACHED_PORTAL ou DEAD_PACMAN
// Lida com colisões, coleta de dots, e atualiza posição com locks
int move_pacman(board_t* board, int pacman_index, command_t* command);

// Move o fantasma baseado no comando
// Se charged=1, faz movimento longo até colidir
// Retorna códigos similares ao move_pacman
int move_ghost(board_t* board, int ghost_index, command_t* command);

// Marca pacman como morto e remove do board
void kill_pacman(board_t* board, int pacman_index);

// Carrega pacman inicial com pontos acumulados
int load_pacman(board_t* board, int points);

// Carrega fantasma inicial (hardcoded para nível estático)
int load_ghost(board_t* board);

// Carrega nível de arquivo .lvl e arquivos .p/.m associados
int load_level(board_t* board, int points);
// Unloads levels loaded by load_level
void unload_level(board_t * board);

// Load a level from a file and return a new board
board_t* load_level_from_file(char* level_path, int accumulated_points, const char* data_folder);

// Sleep for a specified number of milliseconds
void sleep_ms(int milliseconds);

void print_board(board_t* board);

#endif
