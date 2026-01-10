#include "display.h"
#include "board.h"
#include "api.h"
#include <stdlib.h>
#include <ctype.h>


// Inicializa ncurses para o cliente
// Configura: non-blocking, cores, no-echo, etc.
int terminal_init() {
    // Initialize ncurses mode
    initscr();

    // Disable line buffering - lê caracteres imediatamente
    cbreak();

    // Don't echo caracteres digitados na tela
    noecho();

    // Enable teclas especiais (setas, F1-F12, etc.)
    keypad(stdscr, TRUE);

    // Non-blocking: getch() retorna ERR se sem input (importante para threads!)
    nodelay(stdscr, TRUE);

    // Hide cursor (estética)
    curs_set(0);

    // Enable color if terminal supports it
    if (has_colors()) {
        start_color();

        // Define pares de cores (foreground, background)
        // Índices 1-7 usados em draw() e draw_board()
        init_pair(1, COLOR_YELLOW, COLOR_BLACK);  // Pacman
        init_pair(2, COLOR_RED, COLOR_BLACK);     // Ghosts
        init_pair(3, COLOR_BLUE, COLOR_BLACK);    // Walls
        init_pair(4, COLOR_WHITE, COLOR_BLACK);   // Points/dots
        init_pair(5, COLOR_GREEN, COLOR_BLACK);   // UI elements
        init_pair(6, COLOR_MAGENTA, COLOR_BLACK); // Portals
        init_pair(7, COLOR_CYAN, COLOR_BLACK);    // Extra
    }

    // Clear the screen
    clear();

    return 0;
}


// Desenha board recebido do servidor (estrutura Board da API)
// Converte caracteres recebidos (X/#=parede, C=pacman, M=ghost, etc.)
void draw_board_client(Board board) {
    // Clear the screen before redrawing
    clear();

    // Draw the border/title
    attron(COLOR_PAIR(5));
    mvprintw(0, 0, "=== PACMAN GAME ===");
    if (board.game_over) {
        mvprintw(1, 0, " GAME OVER ");
    } else if (board.victory) {
        mvprintw(1, 0, " VICTORY ");
    } else {
        mvprintw(1, 0, " Use W/A/S/D to move | Q to quit");
    }

    // Starting row for the game board (leave space for UI)
    int start_row = 3;

    // Draw the board
    for (int y = 0; y < board.height; y++) {
        for (int x = 0; x < board.width; x++) {
            char ch = board.data[y * board.width + x];

            // Move cursor to position
            move(start_row + y, x);

            // Desenha com cor apropriada
            // Mapeia caracteres recebidos para representação visual
            switch (ch) {
                case 'X': // Wall (parede)
                case '#': // Wall (formato alternativo)
                    attron(COLOR_PAIR(3));
                    addch('X');
                    attroff(COLOR_PAIR(3));
                    break;

                case 'C': // Pacman
                    attron(COLOR_PAIR(1) | A_BOLD);
                    addch('C');
                    attroff(COLOR_PAIR(1) | A_BOLD);
                    break;

                case 'M': // Monster/Ghost
                    attron(COLOR_PAIR(2) | A_BOLD);
                    addch('M');
                    attroff(COLOR_PAIR(2) | A_BOLD);  
                    break;

                case 'G': // Charged Monster/Ghost
                    attron((COLOR_PAIR(2) | A_BOLD) | A_DIM);
                    addch('M');
                    attroff((COLOR_PAIR(2) | A_BOLD) | A_DIM);  
                    break;

                case '.': // Dot
                    attron(COLOR_PAIR(4));
                    addch('.');
                    attroff(COLOR_PAIR(4));
                    break;

                case '@': // Portal
                    attron(COLOR_PAIR(6) | A_BOLD);
                    addch('@');
                    attroff(COLOR_PAIR(6) | A_BOLD);
                    break;

                case ' ': // Empty space
                    addch(' ');
                    break;

                default:
                    addch(ch);
                    break;
            }
        }
    }

    // Draw score/status at the bottom
    attron(COLOR_PAIR(5));
    mvprintw(start_row + board.height + 1, 0, "Points: %d",
             board.accumulated_points);
    attroff(COLOR_PAIR(5));
}

// Converte board interno para string (serialização)
// Usado no servidor para enviar board ao cliente
// RETORNA: string alocada (caller deve dar free)
char* get_board_displayed(board_t* board) {
    size_t buffer_size = (board->width  * board->height) + 1;  // +1 para \0
    char* output = malloc(buffer_size);
    size_t pos = 0;  // Posição atual no buffer de output
    for (int y = 0; y < board->height; y++) {
        for (int x = 0; x < board->width; x++) {
            int index = y * board->width + x;
            char ch = board->board[index].content;
            int ghost_charged = 0;

            for (int g = 0; g < board->n_ghosts; g++) {
                ghost_t* ghost = &board->ghosts[g];
                if (ghost->pos_x == x && ghost->pos_y == y) {
                    if (ghost->charged)
                        ghost_charged = 1;
                    break;
                }
            }

            // Draw with appropriate character
            switch (ch) {
                case 'W': // Wall
                    output[pos++] = '#';
                    break;

                case 'P': // Pacman
                    output[pos++] = 'C';
                    break;

                case 'M': // Monster/Ghost
                    if (ghost_charged) {
                        output[pos++] = 'G'; 
                    } else {
                        output[pos++] = 'M';
                    }
                    break;

                case ' ': // Empty space
                    if (board->board[index].has_portal) {
                        output[pos++] = '@';
                    }
                    else if (board->board[index].has_dot) {
                        output[pos++] = '.';
                    }
                    else
                        output[pos++] = ' ';
                    break;

                default:
                    output[pos++] = ch;
                    break;
            }
        }
    }
    
    output[pos] = '\0';
    return output;
}

void draw_board(board_t* board, int mode) {
    // Clear the screen before redrawing
    clear();

    // Draw the border/title
    attron(COLOR_PAIR(5));
    mvprintw(0, 0, "=== PACMAN GAME ===");
    switch(mode) {
    case DRAW_GAME_OVER:
        mvprintw(1, 0, " GAME OVER ");
        break;

    case DRAW_WIN:
        mvprintw(1, 0, " VICTORY ");
        break;

    case DRAW_MENU:
        mvprintw(1, 0, "Level: %s | Use W/A/S/D to move | Q to quit | G to quicksave ", board->level_name);
        break;
    }


    // Starting row for the game board (leave space for UI)
    int start_row = 3;

    // Draw the board
    for (int y = 0; y < board->height; y++) {
        for (int x = 0; x < board->width; x++) {
            int index = y * board->width + x;
            char ch = board->board[index].content;
            int ghost_charged = 0;

            for (int g = 0; g < board->n_ghosts; g++) {
                ghost_t* ghost = &board->ghosts[g];
                if (ghost->pos_x == x && ghost->pos_y == y) {
                    if (ghost->charged)
                        ghost_charged = 1;
                    break;
                }
            }

            // Move cursor to position
            move(start_row + y, x);

            // Draw with appropriate color
            switch (ch) {
                case 'W': // Wall
                    attron(COLOR_PAIR(3));
                    addch('#');
                    attroff(COLOR_PAIR(3));
                    break;

                case 'P': // Pacman
                    attron(COLOR_PAIR(1) | A_BOLD);
                    addch('C');
                    attroff(COLOR_PAIR(1) | A_BOLD);
                    break;

                case 'M': // Monster/Ghost
                    attron((COLOR_PAIR(2) | A_BOLD) | ((ghost_charged) ? (A_DIM) : (0)));
                    addch('M');
                    attroff((COLOR_PAIR(2) | A_BOLD) | ((ghost_charged) ? (A_DIM) : (0)));
                    break;

                case ' ': // Empty space
                    if (board->board[index].has_portal) {
                        attron(COLOR_PAIR(6));
                        addch('@');
                        attroff(COLOR_PAIR(6));
                    }
                    else if (board->board[index].has_dot) {
                        attron(COLOR_PAIR(4));
                        addch('.');
                        attroff(COLOR_PAIR(4));
                    }
                    else
                        addch(' ');
                    break;

                default:
                    addch(ch);
                    break;
            }
        }
    }

    // Draw score/status at the bottom
    attron(COLOR_PAIR(5));
    mvprintw(start_row + board->height + 1, 0, "Points: %d",
             board->pacmans[0].points); // Assuming first pacman for now
    attroff(COLOR_PAIR(5));
}

void draw(char c, int colour_i, int pos_x, int pos_y) {
    move(pos_y, pos_x);
    attron(COLOR_PAIR(colour_i) | A_BOLD);
    addch(c);
    attroff(COLOR_PAIR(colour_i) | A_BOLD);
}

void refresh_screen() {
    // Update the physical screen with the virtual screen
    refresh();
}

// Lê input do usuário (non-blocking devido a nodelay(TRUE))
// Retorna: 'W'/'A'/'S'/'D'/'Q'/'G' em maiúsculas, -1 se sem input
char get_input() {
    // Get a character from the keyboard
    int ch = getch();

    // getch() retorna ERR (-1) se sem input (non-blocking)
    if (ch == ERR) {
        return -1; // No input (usa -1 em vez de '\0')
    }

    // Converte para maiúscula para padronização
    char upper_ch = toupper((char)ch);

    switch (upper_ch) {
        case 'W':
        case 'S':
        case 'A':
        case 'D':
        case 'Q':
        case 'G':
            return upper_ch;
        
        default:
            return -1; // Invalid key
    }
}

void terminal_cleanup() {
    // Restore terminal settings and clean up ncurses
    endwin();
}

// Define timeout para getch() em milissegundos
// 0 = non-blocking, -1 = blocking infinito, >0 = timeout
void set_timeout(int timeout_ms) {
    timeout(timeout_ms);
}