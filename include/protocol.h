#ifndef PROTOCOL_H
#define PROTOCOL_H

#define MAX_PIPE_PATH_LENGTH 40

// Op codes para identificação de mensagens entre cliente e servidor
enum {
  OP_CODE_CONNECT = 1,     // Cliente requisita conexão
  OP_CODE_DISCONNECT = 2,  // Cliente desconecta
  OP_CODE_PLAY = 3,        // Cliente envia comando de movimento
  OP_CODE_BOARD = 4,       // Servidor envia atualização do board
};

// Mensagem de conexão - enviada pelo cliente para servidor
typedef struct {
    char op_code;
    char req_pipe_path[MAX_PIPE_PATH_LENGTH + 1];    // Caminho do pipe de requisições
    char notif_pipe_path[MAX_PIPE_PATH_LENGTH + 1];  // Caminho do pipe de notificações
} connect_msg_t;

// Mensagem de resposta genérica do servidor
typedef struct {
    char op_code;   // Tipo da operação sendo respondida
    char result;    // 0 = sucesso, 1 = erro
} response_msg_t;

// Mensagem de desconexão
typedef struct {
    char op_code;
} disconnect_msg_t;

// Mensagem de comando de jogo (movimento)
typedef struct {
    char op_code;
    char command;  // W/A/S/D
} play_msg_t;

// Mensagem de atualização do board (header)
// Seguida por width*height bytes de dados do tabuleiro
typedef struct {
    char op_code;
    int width;
    int height;
    int tempo;
    int victory;
    int game_over;
    int accumulated_points;
    // Após esta struct, vem width*height bytes com conteúdo do board
} board_msg_t;

#endif