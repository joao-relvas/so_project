#define MAX_CLIENTS 10

void* accept_connections(void* arg);
void* process_clients(void* arg);
void* send_board_update(int cleint_index);
void init_game(char* level_file);
void update_game();