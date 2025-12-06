#ifndef UI_NCURSES_H
#define UI_NCURSES_H

#include <stddef.h>

void ui_init(void);
void ui_shutdown(void);
void ui_print_message(const char *msg);
void ui_get_input(char *buf, size_t len);

#endif
