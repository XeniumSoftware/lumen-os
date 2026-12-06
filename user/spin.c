#include "ulib.h"
int main(void) {
    puts("spin: burning CPU in user mode; the desktop must stay responsive. Ctrl+C stops me.");
    unsigned long last = ticks(); int n = 0;
    volatile unsigned long x = 0;
    for (;;) {
        x++;
        if (ticks() - last >= 100) { last = ticks(); printf("spin: %d s\n", ++n); }
    }
}
