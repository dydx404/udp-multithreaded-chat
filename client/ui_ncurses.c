#include <ncurses.h>
#include <stdlib.h>
#include <string.h>

#include "ui_ncurses.h"

static WINDOW *chat_win = NULL;
static WINDOW *input_win = NULL;

void ui_init()
{
    initscr();

    cbreak();        // ✅ simpler than raw()
    noecho();        // ✅ do not echo input
    keypad(stdscr, TRUE);

    // ✅ Explicitly bind input to stdin
    setvbuf(stdin, NULL, _IONBF, 0);

    // ✅ Kill mouse completely
    mousemask(0, NULL);
    mouseinterval(0);

    int rows, cols;
    getmaxyx(stdscr, rows, cols);

    int input_height = 3;
    int chat_height = rows - input_height;

    chat_win  = newwin(chat_height, cols, 0, 0);
    input_win = newwin(input_height, cols, chat_height, 0);

    scrollok(chat_win, TRUE);
    keypad(input_win, TRUE);

    box(input_win, 0, 0);

    wrefresh(chat_win);
    wrefresh(input_win);
}


void ui_shutdown()
{
    endwin();
}

void ui_print_message(const char *msg)
{
    wprintw(chat_win, "%s\n", msg);
    wrefresh(chat_win);
}

void ui_get_input(char *buf, size_t len)
{
    werase(input_win);
    box(input_win, 0, 0);
    mvwprintw(input_win, 1, 2, "> ");
    wrefresh(input_win);

    int ch;
    int i = 0;

    keypad(input_win, TRUE);   // ✅ REQUIRED for KEY_BACKSPACE

    while (1) {
        ch = wgetch(input_win);

        // ✅ ENTER
        if (ch == '\n' || ch == KEY_ENTER) {
            break;
        }

        // ✅ BACKSPACE (ALL REAL CASES)
        if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
            if (i > 0) {
                i--;
                buf[i] = '\0';

                mvwprintw(input_win, 1, 4, "%-*s", (int)len - 1, buf);
                wmove(input_win, 1, 4 + i);
                wrefresh(input_win);
            }
            continue;
        }

        // ✅ IGNORE CONTROL GARBAGE
        if (ch < 32 || ch > 126) {
            continue;
        }

        // ✅ NORMAL CHARACTER
        if (i < (int)len - 1) {
            buf[i++] = (char)ch;
            buf[i] = '\0';

            mvwaddch(input_win, 1, 4 + i - 1, ch);
            wrefresh(input_win);
        }
    }

    buf[i] = '\0';
}
