#pragma once
void tty_input(const char *s, int n);     /* the terminal hands a typed line to whoever reads stdin */
void tty_eof(void);                       /* Ctrl+D */
int  tty_read(char *buf, int n);          /* -1: nothing yet (caller blocks), 0: EOF, >0: bytes */
void tty_flush(void);
