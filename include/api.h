#ifndef API_H
#define API_H

// Estrutura que representa o tabuleiro recebido do servidor
// Contém dimensões, tempo, estado do jogo e dados serializados
typedef struct {
  int width;      // Largura do tabuleiro
  int height;     // Altura do tabuleiro
  int tempo;      // Milissegundos por jogada
  int victory;    // 1 se atingiu vitória (portal)
  int game_over;  // 1 se perdeu (morreu)
  int accumulated_points;  // Pontos totais
  char* data;     // String com width*height caracteres (row-major)
} Board;

// Conecta ao servidor criando pipes e enviando requisição
// req_pipe_path: pipe para enviar comandos (cliente -> servidor)
// notif_pipe_path: pipe para receber updates (servidor -> cliente)
// server_pipe_path: pipe de registro do servidor
// Retorna 0 em sucesso, 1 em erro
int pacman_connect(char const *req_pipe_path, char const *notif_pipe_path, char const *server_pipe_path);

// Envia um comando de movimento para o servidor
// command: 'W'/'A'/'S'/'D' para movimento
void pacman_play(char command);

// Desconecta do servidor fechando pipes e limpando recursos
// Retorna 0 em sucesso, 1 em erro
int pacman_disconnect();

// Recebe atualização do tabuleiro do servidor (bloqueante)
// Lê do notif_pipe e preenche estrutura Board
// IMPORTANTE: board.data é alocado dinamicamente - deve dar free
Board receive_board_update(void);

#endif