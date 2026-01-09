#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <sys/ioctl.h>

struct termios orig_termios;

int cx = 0;
int cy = 0;
int screenrows;
int screencols;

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

//funcao para garantir que o terminal nao fica com frames, cursores e conteudo antigo. redesenha tudo a partir do inicio.
void editorRefreshScreen(void) {
    write(STDOUT_FILENO, "\x1b[?25l", 6);   // esconder cursor
    write(STDOUT_FILENO, "\x1b[2J", 4);
    write(STDOUT_FILENO, "\x1b[H", 3);

    // desenhar linhas de texto (~) menos a última (status bar)
    for (int y = 0; y < screenrows - 1; y++) {
        write(STDOUT_FILENO, "~\r\n", 3);
    }

    // status bar na última linha
    char status[80];
    int len = snprintf(
        status,
        sizeof(status),
        "Ln %d, Col %d",
        cy + 1,
        cx + 1
    );
    if (len > screencols) len = screencols;

    // ir à última linha, coluna 1
    char buf[32];
    snprintf(buf, sizeof(buf), "\x1b[%d;1H", screenrows);
    write(STDOUT_FILENO, buf, strlen(buf));

    write(STDOUT_FILENO, status, len);

    // voltar a pôr o cursor na posição lógica
    snprintf(buf, sizeof(buf), "\x1b[%d;%dH", cy + 1, cx + 1);
    write(STDOUT_FILENO, buf, strlen(buf));

    write(STDOUT_FILENO, "\x1b[?25h", 6);   // mostrar cursor
}

int main(void) {
    enableRawMode();

    while (1) {
        editorRefreshScreen();
	getWindowSize();
        char c;
        if (read(STDIN_FILENO, &c, 1) != 1)
            continue;

        if (c == 'q')
            break;

        if (c == '\x1b') {
            char seq[2];
            if (read(STDIN_FILENO, &seq[0], 1) != 1) continue;
            if (read(STDIN_FILENO, &seq[1], 1) != 1) continue;

            if (seq[0] == '[') {
                switch (seq[1]) {
                    case 'A': // up
    			if (cy > 0) cy--;
    			break;
		    case 'B': // down
    		    	if (cy < screenrows - 2) cy++; // -2 porque última linha é status
    			break;
		    case 'C': // right
    			if (cx < screencols - 1) cx++;
    		        break;
		    case 'D': // left
    			if (cx > 0) cx--;
		    	break;

                }
            }
        }
    }

    return 0;
}
