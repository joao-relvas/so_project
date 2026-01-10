#include "api.h"
#include "display.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <signal.h>

// Flag global para controlar loop principal
static volatile int running = 1;

// Mutex e board global para compartilhar entre threads
static pthread_mutex_t board_mutex = PTHREAD_MUTEX_INITIALIZER;
static Board current_board = {0};

// Signal handler para Ctrl+C (SIGINT) e SIGTERM
// Seta flag para terminar gracefully
void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

// Thread que recebe atualizações do servidor continuamente
// Atualiza current_board e desenha na tela
void* receive_updates_thread(void* arg) {
    (void)arg;
    
    while (running) {
        // Bloqueante: aguarda atualização do servidor
        Board board = receive_board_update();
        
        if (board.data == NULL) {
            // Conexão perdida ou erro
            running = 0;
            break;
        }
        
        // Atualiza board global (thread-safe com mutex)
        pthread_mutex_lock(&board_mutex);
        
        // Libera board antigo
        if (current_board.data) {
            free(current_board.data);
        }
        
        current_board = board;  // Copia estrutura
        pthread_mutex_unlock(&board_mutex);
        
        // Draw the board
        draw_board_client(board);
        
        // Check for game over or victory
        if (board.game_over || board.victory) {
            running = 0;
        }
    }
    
    return NULL;
}

// Função principal do cliente
// ARGUMENTOS: client_id, register_pipe, pacman_file (não usado)
int main(int argc, char* argv[]) {
    if (argc != 4) {
        fprintf(stderr, "Usage: %s <client_id> <register_pipe> <pacman_file>\n", argv[0]);
        fprintf(stderr, "Example: %s cliente1 /tmp/pacmanist_register data/1.p\n", argv[0]);
        return 1;
    }
    
    char* client_id = argv[1];
    char* register_pipe = argv[2];
    char* pacman_file = argv[3];
    
    (void)pacman_file; // Não usado nesta versão simplificada
    
    // Setup signal handlers para shutdown graceful
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    // Cria paths dos pipes com base no client_id
    char req_pipe_path[256];
    char notif_pipe_path[256];
    snprintf(req_pipe_path, sizeof(req_pipe_path), "/tmp/%s_req", client_id);
    snprintf(notif_pipe_path, sizeof(notif_pipe_path), "/tmp/%s_notif", client_id);
    
    printf("PacmanIST Client starting...\n");
    printf("Client ID: %s\n", client_id);
    printf("Request pipe: %s\n", req_pipe_path);
    printf("Notification pipe: %s\n", notif_pipe_path);
    printf("Connecting to server at %s...\n", register_pipe);
    
    // Connect to server
    if (pacman_connect(req_pipe_path, notif_pipe_path, register_pipe) != 0) {
        fprintf(stderr, "Failed to connect to server\n");
        return 1;
    }
    
    printf("Connected successfully!\n");
    printf("Starting game...\n");
    
    // Initialize terminal
    terminal_init();
    
    // Create receiver thread
    pthread_t receiver_thread;
    if (pthread_create(&receiver_thread, NULL, receive_updates_thread, NULL) != 0) {
        perror("pthread_create");
        terminal_cleanup();
        pacman_disconnect();
        return 1;
    }
    
    // Loop principal de input
    // Usa set_timeout para non-blocking (50ms)
    set_timeout(50); // Non-blocking input com 50ms timeout
    
    while (running) {
        char input = get_input();
        
        // -1 = sem input disponível (não \0 como antes)
        if (input == -1) {
            usleep(10000); // 10ms sleep to avoid busy-wait
            
            // Check game state periodically
            pthread_mutex_lock(&board_mutex);
            int game_over = current_board.game_over;
            int victory = current_board.victory;
            pthread_mutex_unlock(&board_mutex);
            
            if (game_over || victory) {
                usleep(2000000); // Wait 2 seconds to show final screen
                running = 0;
                break;
            }
            continue;
        }
        
        if (input == 'Q') {
            running = 0;
            break;
        }
        
        // Send valid commands to server (already uppercase from get_input)
        if (input == 'W' || input == 'A' || input == 'S' || input == 'D') {
            pacman_play(input);
        }
        
        // Check game state
        pthread_mutex_lock(&board_mutex);
        int game_over = current_board.game_over;
        int victory = current_board.victory;
        pthread_mutex_unlock(&board_mutex);
        
        if (game_over) {
            usleep(1500000); // small pause to show result
            running = 0;
            break;
        }
        
        if (victory) {
            // Keep running so player can continue or quit manually
            // Do not auto-exit; just slow down polling
            usleep(50000);
            continue;
        }
        
        usleep(10000); // 10ms sleep to avoid busy-wait
    }
    
    // Wait for receiver thread to finish
    pthread_join(receiver_thread, NULL);
    
    // Cleanup
    terminal_cleanup();
    
    printf("\nDisconnecting from server...\n");
    pacman_disconnect();
    
    // Display final score
    pthread_mutex_lock(&board_mutex);
    int final_score = current_board.accumulated_points;
    int game_over = current_board.game_over;
    int victory = current_board.victory;
    
    if (current_board.data) {
        free(current_board.data);
        current_board.data = NULL;
    }
    pthread_mutex_unlock(&board_mutex);
    
    printf("\n===================\n");
    printf("  GAME OVER\n");
    printf("===================\n");
    printf("Final Score: %d\n", final_score);
    
    if (victory) {
        printf("Status: VICTORY!\n");
    } else if (game_over) {
        printf("Status: Game Over\n");
    }
    
    printf("\nThank you for playing!\n");
    
    return 0;
}
