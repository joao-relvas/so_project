#include "board.h"
#include <stdio.h>
#include <stdlib.h>

int main() {
    // Abre ficheiro de debug
    open_debug_file("test_output.txt");
    
    // Carrega o nível do ficheiro .lvl
    printf("Loading level from data/1.lvl...\n");
    board_t* board = load_level_from_file("data/1.lvl", 0);
    
    if (!board) {
        printf("Failed to load level!\n");
        close_debug_file();
        return 1;
    }
    
    printf("Level loaded successfully!\n");
    printf("Dimensions: %dx%d\n", board->width, board->height);
    printf("Tempo: %d ms\n", board->tempo);
    printf("Pacman file: %s\n", board->pacman_file);
    printf("Number of ghosts: %d\n", board->n_ghosts);
    
    // Imprime informação do pacman
    printf("\n=== PACMAN INFO ===\n");
    printf("Position: (%d, %d)\n", board->pacmans[0].pos_x, board->pacmans[0].pos_y);
    printf("Passo: %d\n", board->pacmans[0].passo);
    printf("Alive: %d\n", board->pacmans[0].alive);
    printf("Number of moves: %d\n", board->pacmans[0].n_moves);
    printf("Moves: ");
    for (int i = 0; i < board->pacmans[0].n_moves && i < 10; i++) {
        printf("%c ", board->pacmans[0].moves[i].command);
    }
    printf("\n");
    
    // Imprime informação dos ghosts
    for (int i = 0; i < board->n_ghosts; i++) {
        printf("\n=== GHOST %d INFO ===\n", i);
        printf("File: %s\n", board->ghosts_files[i]);
        printf("Position: (%d, %d)\n", board->ghosts[i].pos_x, board->ghosts[i].pos_y);
        printf("Passo: %d\n", board->ghosts[i].passo);
        printf("Number of moves: %d\n", board->ghosts[i].n_moves);
        printf("Moves: ");
        for (int j = 0; j < board->ghosts[i].n_moves && j < 10; j++) {
            printf("%c ", board->ghosts[i].moves[j].command);
        }
        printf("\n");
    }
    
    // Imprime o board
    printf("\n=== BOARD ===\n");
    for (int y = 0; y < board->height; y++) {
        for (int x = 0; x < board->width; x++) {
            int idx = y * board->width + x;
            char c = board->board[idx].content;
            if (c == ' ' && board->board[idx].has_dot) {
                printf(".");
            } else if (c == ' ' && board->board[idx].has_portal) {
                printf("@");
            } else {
                printf("%c", c);
            }
        }
        printf("\n");
    }
    
    // Escreve no debug file
    print_board(board);
    
    // Cleanup
    unload_level(board);
    free(board);
    close_debug_file();
    
    printf("\nTest completed! Check test_output.txt for debug info.\n");
    return 0;
}
