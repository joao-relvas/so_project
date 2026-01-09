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

struct Session {
    int id;
    int req_pipe;
    int notif_pipe;
    char req_pipe_path[MAX_PIPE_PATH_LENGTH + 1];
    char notif_pipe_path[MAX_PIPE_PATH_LENGTH + 1];
};

static struct Session session = {.id = -1};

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

int pacman_connect(char const *req_pipe_path, char const *notif_pipe_path, char const *server_pipe_path) {
    unlink(req_pipe_path);
    unlink(notif_pipe_path);

    if (mkfifo(req_pipe_path, 0666) == -1) return 1;
    if (mkfifo(notif_pipe_path, 0666) == -1) return 1;

    strncpy(session.req_pipe_path, req_pipe_path, MAX_PIPE_PATH_LENGTH);
    strncpy(session.notif_pipe_path, notif_pipe_path, MAX_PIPE_PATH_LENGTH);

    int server_pipe = open(server_pipe_path, O_WRONLY);
    if (server_pipe == -1) return 1;

    uint8_t op_code = OP_CODE_CONNECT;
    write_exact(server_pipe, &op_code, 1);
    write_exact(server_pipe, req_pipe_path, strlen(req_pipe_path) + 1);
    write_exact(server_pipe, notif_pipe_path, strlen(notif_pipe_path) + 1);
    close(server_pipe);

    session.notif_pipe = open(notif_pipe_path, O_RDONLY);
    if (session.notif_pipe == -1) return 1;

    response_msg_t response;
    if (read_exact(session.notif_pipe, &response, sizeof(response)) != sizeof(response)) return 1;
    if (response.op_code != OP_CODE_CONNECT || response.result != 0) return 1;

    session.req_pipe = open(req_pipe_path, O_WRONLY);
    if (session.req_pipe == -1) return 1;

    session.id = 1;
    return 0;
}

void pacman_play(char command) {
    if (session.id == -1) return;

    struct {
        uint8_t op;
        char cmd;
    } msg = { OP_CODE_PLAY, command };

    write_exact(session.req_pipe, &msg, sizeof(msg));
}

int pacman_disconnect() {
    if (session.id == -1) return 1;

    uint8_t op = OP_CODE_DISCONNECT;
    write_exact(session.req_pipe, &op, 1);

    close(session.req_pipe);
    close(session.notif_pipe);
    unlink(session.req_pipe_path);
    unlink(session.notif_pipe_path);

    session.id = -1;
    return 0;
}

Board receive_board_update(void) {
    Board board = {0};
    if (session.id == -1) return board;

    board_msg_t msg;
    if (read_exact(session.notif_pipe, &msg, sizeof(msg)) != sizeof(msg))
        return board;

    if (msg.op_code != OP_CODE_BOARD)
        return board;

    board.width = msg.width;
    board.height = msg.height;
    board.tempo = msg.tempo;
    board.victory = msg.victory;
    board.game_over = msg.game_over;
    board.accumulated_points = msg.accumulated_points;

    int data_size = board.width * board.height;
    board.data = malloc(data_size + 1);
    if (!board.data) return board;

    if (read_exact(session.notif_pipe, board.data, data_size) != data_size) {
        free(board.data);
        board.data = NULL;
        return board;
    }

    board.data[data_size] = '\0';
    return board;
}
