#ifndef PROTOCOL_H
#define PROTOCOL_H

#define MAX_PIPE_PATH_LENGTH 40

enum {
  OP_CODE_CONNECT = 1,
  OP_CODE_DISCONNECT = 2,
  OP_CODE_PLAY = 3,
  OP_CODE_BOARD = 4,
};

// Message structures
typedef struct {
    char op_code;
    char req_pipe_path[MAX_PIPE_PATH_LENGTH + 1];
    char notif_pipe_path[MAX_PIPE_PATH_LENGTH + 1];
} connect_msg_t;

typedef struct {
    char op_code;
    char result; // 0 = success, 1 = error
} response_msg_t;

typedef struct {
    char op_code;
} disconnect_msg_t;

typedef struct {
    char op_code;
    char command;
} play_msg_t;

typedef struct {
    char op_code;
    int width;
    int height;
    int tempo;
    int victory;
    int game_over;
    int accumulated_points;
    // followed by board data (width * height bytes)
} board_msg_t;

#endif