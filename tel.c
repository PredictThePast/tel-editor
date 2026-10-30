#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <signal.h>


int cx = 0;
int cy = 0;
int rowoff = 0;
int screenrows;
int screencols;
int gutter_width = 3;

struct termios orig_termios;

typedef struct editorRow {
    int size;     // número de chars na linha
    char *chars;  // conteúdo da linha (string, sem '\n')
} editorRow;

int numrows = 0;
editorRow *row = NULL;

void die(const char *s) {
    write(STDOUT_FILENO, "\x1b[2J", 4);
    write(STDOUT_FILENO, "\x1b[H", 3);
    perror(s);
    exit(1);
}

void disableRawMode(void) {
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios) == -1)
        die("tcsetattr");
}

void enableRawMode(void) {
    if (tcgetattr(STDIN_FILENO, &orig_termios) == -1)
        die("tcgetattr");
    atexit(disableRawMode);

    struct termios raw = orig_termios;

    raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~(OPOST);
    raw.c_cflag |= (CS8);
    raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 1;

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1)
        die("tcsetattr");
}

void getWindowSize(void) {
    struct winsize ws;

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1 || ws.ws_col == 0) {
        die("ioctl");
    } else {
        screenrows = ws.ws_row;
        screencols = ws.ws_col;
    }
}

void handleSigWinch(int sig) {
    (void)sig;          // evitar warning
    getWindowSize();    // volta a ler ws_row/ws_col
}

void editorDrawRows(void) {
    for (int y = 0; y < screenrows - 1; y++) {
        int filerow = y + rowoff;   // linha do buffer correspondente à linha y do ecrã

        char buf[64];

        // gutter com número de linha real (filerow + 1)
        int len = snprintf(
            buf, sizeof(buf),
            "\x1b[34m%d \x1b[0m",
            filerow + 1
        );
        if (len > screencols) len = screencols;
        write(STDOUT_FILENO, buf, len);

        if (filerow < numrows) {
            int textlen = row[filerow].size;
            if (textlen > screencols - gutter_width)
                textlen = screencols - gutter_width;
            write(STDOUT_FILENO, row[filerow].chars, textlen);
        }

        write(STDOUT_FILENO, "\r\n", 2);
    }
}

void editorInsertRow(int at, const char *s, size_t len) {
    if (at < 0 || at > numrows) return;

    row = realloc(row, sizeof(editorRow) * (numrows + 1));
    memmove(&row[at + 1], &row[at], sizeof(editorRow) * (numrows - at));

    row[at].size = (int)len;
    row[at].chars = malloc(len + 1);
    memcpy(row[at].chars, s, len);
    row[at].chars[len] = '\0';

    numrows++;
}

void editorRowInsertChar(editorRow *r, int at, int c) {
    if (at < 0) at = 0;
    if (at > r->size) {
        r->chars = realloc(r->chars, at + 2);
        memset(r->chars + r->size, ' ', at - r->size);
        r->size = at;
        r->chars[r->size] = '\0';
    }

    r->chars = realloc(r->chars, r->size + 2);
    memmove(&r->chars[at + 1], &r->chars[at], r->size - at + 1);
    r->size++;
    r->chars[at] = (char)c;
}

void editorEnsureRowExists(int y) {
    while (numrows <= y) {
        editorInsertRow(numrows, "", 0);
    }
}

void editorInsertChar(int c) {
    editorEnsureRowExists(cy);  // garante linha cy

    editorRowInsertChar(&row[cy], cx, c);
    cx++;
}

void editorInsertNewline(void) {
    editorEnsureRowExists(cy);

    editorRow *r = &row[cy];

    if (cx >= r->size) {
        // Enter no fim (ou linha vazia): cria linha vazia abaixo
        editorInsertRow(cy + 1, "", 0);
        cy++;
        cx = 0;
    } else {
        // Enter no meio: divide a linha em duas
        editorInsertRow(cy + 1, &r->chars[cx], r->size - cx);
        r = &row[cy];           // pode ter mudado
        r->size = cx;
        r->chars[cx] = '\0';
        cy++;
        cx = 0;
    }
}

void editorRefreshScreen(void) {
    write(STDOUT_FILENO, "\x1b[?25l", 6);
    write(STDOUT_FILENO, "\x1b[2J", 4);
    write(STDOUT_FILENO, "\x1b[H", 3);

    editorDrawRows();

    // status bar na última linha
    char status[80];
    int len = snprintf(status, sizeof(status),
                       "\x1b[47m\x1b[30mLn %d, Col %d\x1b[0m",
                       cy + 1, cx + 1);          // linha/coluna lógicas
    if (len > screencols) len = screencols;

    char buf[32];

    // desenhar status bar
    snprintf(buf, sizeof(buf), "\x1b[%d;1H", screenrows);
    write(STDOUT_FILENO, buf, strlen(buf));
    write(STDOUT_FILENO, status, len);

    // colocar cursor na posição relativa à janela
    snprintf(buf, sizeof(buf),
             "\x1b[%d;%dH",
             (cy - rowoff) + 1,
             cx + gutter_width + 1);
    write(STDOUT_FILENO, buf, strlen(buf));

    write(STDOUT_FILENO, "\x1b[?25h", 6);
}

void editorScroll(void) {
    if (cy < rowoff) {
        rowoff = cy;
    }
    if (cy >= rowoff + screenrows - 1) {
        rowoff = cy - (screenrows - 2);
        if (rowoff < 0) rowoff = 0;
    }
}


int main(void) {
    enableRawMode();
    getWindowSize();
    signal(SIGWINCH, handleSigWinch);

    while (1) {
        editorScroll();
        editorRefreshScreen();

        char c;
        if (read(STDIN_FILENO, &c, 1) != 1)
            continue;

        if (c == 17)//CTRL + Q
            break;

        if (c == '\x1b') {// Ao pressionar na seta, o terminal envia uma sequencia de 3 caracteres(ESC, [, seta(ABCD))
            char seq[2];

            if (read(STDIN_FILENO, &seq[0], 1) != 1) continue;
            if (read(STDIN_FILENO, &seq[1], 1) != 1) continue;

            if (seq[0] == '[') {
                switch (seq[1]) {
                    case 'A': // up
                        if (cy > 0) cy--;
                        break;
                    case 'B': // down
                        if (cy < numrows - 1) {
                            cy++;
                        } else {
                            // se já estás na última linha do buffer, só deixas descer
                            // enquanto ainda houver espaço visível (sem criar linhas novas)
                            if ((cy - rowoff) < screenrows - 2)
                                cy++;
                        }
                        break;
                    // case 'B': // down
                    //     if (cy < numrows - 1) {
                    //         // ainda há linhas abaixo no buffer → só desce
                    //         cy++;
                    //     } else {
                    //         // estamos na última linha do buffer
                    //         if ((cy - rowoff) >= screenrows - 2) {
                    //             // também é a última linha visível → cria nova linha
                    //             editorInsertRow(numrows, "", 0);
                    //             cy++;
                    //         } else {
                    //             // ainda há espaço visível → só move o cursor
                    //             cy++;
                    //         }
                    //     }
                    //     break;
                    case 'C': // right
                        if (cx < screencols - gutter_width - 1) cx++;
                        break;
                    case 'D': // left
                        if (cx > 0) cx--;
                        break;
                }
            }

            // clamp de cx apenas na lógica de texto
            if (cx < 0) cx = 0;
            if (cx > screencols - gutter_width - 1) cx = screencols - gutter_width - 1;
            continue;
        }

        if (c == '\r' || c == '\n') {
            editorInsertNewline();
            continue;
        }
        // só aqui tratamos texto normal
        if (c >= 32 && c <= 126) {
            editorInsertChar(c);
        }
    }

    return 0;
}

