#include "tty.h"
#include "proc.h"
#define TQ 1024
static char q[TQ]; static int qh, qt, eof;
void tty_flush(void) { qh = qt = 0; eof = 0; }
void tty_input(const char *s, int n) {
    for (int i = 0; i < n; i++) { int nx = (qh + 1) % TQ; if (nx == qt) break; q[qh] = s[i]; qh = nx; }
    proc_wake_tty();
}
void tty_eof(void) { eof = 1; proc_wake_tty(); }
int tty_read(char *buf, int n) {
    if (qh == qt) { if (eof) { eof = 0; return 0; } return -1; }
    int k = 0;
    while (k < n && qh != qt) { char c = q[qt]; qt = (qt + 1) % TQ; buf[k++] = c; if (c == '\n') break; }
    return k;
}
