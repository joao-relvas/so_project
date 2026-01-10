#include <stdlib.h>
#include <stdio.h> //snprintf
#include <unistd.h>
#include <stdarg.h>
#include <time.h>

// File descriptor global para arquivo de debug
FILE * debugfile;

// Abre arquivo para log de debug
// Se falhar, usa stderr como fallback
void open_debug_file(char *filename) {
    debugfile = fopen(filename, "w");
    if (!debugfile) {
        fprintf(stderr, "Warning: Could not open debug file %s\n", filename);
        debugfile = stderr;  // Fallback to stderr
    }
}

// Fecha arquivo de debug (se não for stderr)
void close_debug_file() {
    if (debugfile && debugfile != stderr) {
        fclose(debugfile);
    }
}

// Escreve mensagem de debug (printf-style)
// Faz flush imediato para garantir persistência
void debug(const char * format, ...) {
    if (!debugfile) return;  // Safety check
    
    va_list args;
    va_start(args, format);
    vfprintf(debugfile, format, args);
    va_end(args);

    fflush(debugfile);
}

// Sleep em milissegundos (versão duplicada, também está em board.c)
void sleep_ms(int milliseconds) {
    struct timespec ts;
    ts.tv_sec = milliseconds / 1000;
    ts.tv_nsec = (milliseconds % 1000) * 1000000;
    nanosleep(&ts, NULL);
}