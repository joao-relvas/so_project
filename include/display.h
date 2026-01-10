#ifndef DISPLAY_H
#define DISPLAY_H

#include "api.h"
#include <ncurses.h>
#include <board.h>

// Modos de desenho do tabuleiro
#define DRAW_GAME_OVER 0  // Mostra mensagem de game over
#define DRAW_WIN 1        // Mostra mensagem de vitória
#define DRAW_MENU 2       // Mostra menu normal de jogo


// Inicializa ncurses: desabilita echo, habilita cores, configura non-blocking
// Retorna 0 em sucesso
int terminal_init();

// Desenha board do cliente (recebido do servidor via API)
void draw_board_client(Board board);

// Obtém representação em string do board (para serialização)
// RETORNA: string alocada dinamicamente - dar free depois
char* get_board_displayed(board_t* board);

// Desenha board do servidor (local) com modo específico
// mode: DRAW_GAME_OVER, DRAW_WIN ou DRAW_MENU
void draw_board(board_t* board, int mode);

// Desenha caractere c na posição (pos_x, pos_y) com cor colour_i
// Cores predefinidas: 1=Yellow, 2=Red, 3=Blue, 4=White, 5=Green, 6=Magenta, 7=Cyan
void draw(char c, int colour_i, int pos_x, int pos_y);

// Atualiza a tela (chama ncurses refresh)
void refresh_screen();

// Lê input do usuário de forma non-blocking
// Retorna: 'W'/'A'/'S'/'D'/'Q'/'G' em maiúsculas, ou -1 se nenhum input
char get_input();

// Limpa e restaura terminal (chama endwin)
void terminal_cleanup();

// Define timeout para getch() (milissegundos)
// Usado para controlar se input bloqueia ou não
void set_timeout(int tempo_ms);

#endif
