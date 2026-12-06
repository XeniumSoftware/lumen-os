#include "ulib.h"
int main(void) {
    struct psinfo p[24];
    int n = ps(p, 24);
    puts("PID  PPID STATE  NAME");
    for (int i = 0; i < n; i++)
        printf("%3d  %4d %s  %s\n", p[i].pid, p[i].ppid, p[i].state == 1 ? "run   " : p[i].state == 2 ? "wait  " : "zombie", p[i].name);
    return 0;
}
