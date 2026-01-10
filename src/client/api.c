#include "api.h"
#include "protocol.h"
#include "debug.h"

#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <stdint.h>

// Estrutura interna da sessão do cliente
// Mantém file descriptors dos pipes e caminhos
struct Session {
    int id;          // ID da sessão (-1 = não conectado)
    int req_pipe;    // FD do pipe de requisições (envio)
    int notif_pipe;  // FD do pipe de notificações (recepção)
    char req_pipe_path[MAX_PIPE_PATH_LENGTH + 1];
    char notif_pipe_path[MAX_PIPE_PATH_LENGTH + 1];
};

// Sessão global do cliente (singleton)
// id=-1 indica que não está conectado
static struct Session session = {.id = -1};

// Helper: lê exatamente 'size' bytes (trata leituras parciais)
static ssize_t read_exact(int fd, void *buf, size_t size) {
    size_t total = 0;
    while (total < size) {
        ssize_t r = read(fd, (char*)buf + total, size - total);
        if (r <= 0) return r;
        total += r;
    }
    return total;
}

static ssize_t write_exact(int fd, const void *buf, size_t size) {
    size_t total = 0;
    while (total < size) {
        ssize_t w = write(fd, (char*)buf + total, size - total);
        if (w <= 0) return w;
        total += w;
    }
    return total;
}

// Conecta ao servidor criando pipes e enviando mensagem de conexão
// PASSOS: 1) Cria pipes locais, 2) Envia connect_msg, 3) Aguarda resposta
// Retorna: 0 em sucesso, 1 em erro
int pacman_connect(char const *req_pipe_path, char const *notif_pipe_path, char const *server_pipe_path) {
    // Remove pipes antigos se existirem (cleanup)
    unlink(req_pipe_path);
    unlink(notif_pipe_path);

    // Cria pipes nomeados (FIFOs) para comunicação
    if (mkfifo(req_pipe_path, 0666) == -1) return 1;
    if (mkfifo(notif_pipe_path, 0666) == -1) return 1;

    strncpy(session.req_pipe_path, req_pipe_path, MAX_PIPE_PATH_LENGTH);
    strncpy(session.notif_pipe_path, notif_pipe_path, MAX_PIPE_PATH_LENGTH);

    // Abre pipe de registro do servidor (modo escrita)
    int server_pipe = open(server_pipe_path, O_WRONLY);
    if (server_pipe == -1) return 1;

    // Envia mensagem de conexão: opcode + caminhos dos pipes
    uint8_t op_code = OP_CODE_CONNECT;
    write_exact(server_pipe, &op_code, 1);
    write_exact(server_pipe, req_pipe_path, strlen(req_pipe_path) + 1);  // +1 para \0
    write_exact(server_pipe, notif_pipe_path, strlen(notif_pipe_path) + 1);
    close(server_pipe);

    // Abre pipe de notificação para receber resposta (BLOQUEANTE)
    session.notif_pipe = open(notif_pipe_path, O_RDONLY);
    if (session.notif_pipe == -1) return 1;

    // Lê resposta do servidor (bloqueante)
    response_msg_t response;
    if (read_exact(session.notif_pipe, &response, sizeof(response)) != sizeof(response)) return 1;
    // Verifica se conexão foi aceita (result=0)
    if (response.op_code != OP_CODE_CONNECT || response.result != 0) return 1;

    session.req_pipe = open(req_pipe_path, O_WRONLY);
    if (session.req_pipe == -1) return 1;

    session.id = 1;
    return 0;
}

// Envia comando de movimento para o servidor
// command: 'W'/'A'/'S'/'D'
void pacman_play(char command) {
    if (session.id == -1) return;  // Não conectado, ignora

    // Monta mensagem com opcode e comando
    struct {
        uint8_t op;
        char cmd;
    } msg = { OP_CODE_PLAY, command };

    write_exact(session.req_pipe, &msg, sizeof(msg));
}

// Desconecta do servidor: envia disconnect, fecha pipes, remove FIFOs
// Retorna: 0 em sucesso, 1 se não estava conectado
int pacman_disconnect() {
    if (session.id == -1) return 1;  // Já desconectado

    uint8_t op = OP_CODE_DISCONNECT;
    write_exact(session.req_pipe, &op, 1);

    close(session.req_pipe);
    close(session.notif_pipe);
    unlink(session.req_pipe_path);
    unlink(session.notif_pipe_path);

    session.id = -1;
    return 0;
}

// Recebe atualização do board do servidor (BLOQUEANTE)
// Lê header + dados serializados e aloca board.data
// IMPORTANTE: caller deve dar free(board.data) depois de usar
Board receive_board_update(void) {
    Board board = {0};  // Inicializa zerado
    if (session.id == -1) return board;  // Não conectado

    // Lê header da mensagem
    board_msg_t msg;
    if (read_exact(session.notif_pipe, &msg, sizeof(msg)) != sizeof(msg))
        return board;  // Erro ou EOF

    if (msg.op_code != OP_CODE_BOARD)
        return board;  // Mensagem inválida

    board.width = msg.width;
    board.height = msg.height;
    board.tempo = msg.tempo;
    board.victory = msg.victory;
    board.game_over = msg.game_over;
    board.accumulated_points = msg.accumulated_points;

    // Aloca memória para dados do board (width*height)
    int data_size = board.width * board.height;
    board.data = malloc(data_size + 1);  // +1 para \0
    if (!board.data) return board;

    if (read_exact(session.notif_pipe, board.data, data_size) != data_size) {
        free(board.data);
        board.data = NULL;
        return board;
    }

    board.data[data_size] = '\0';
    return board;
}
