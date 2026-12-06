#include "ulib.h"
int main(int argc, char **argv) {
    const char *how = argc > 1 ? argv[1] : "null";
    printf("crash: about to misbehave (%s) - the kernel should survive this\n", how);
    if (!strcmp(how, "null")) { *(volatile int *)0 = 1; }
    else if (!strcmp(how, "kernel")) { volatile int v = *(volatile int *)0xFFFF800000100000ull; (void)v; }
    else if (!strcmp(how, "div")) { __asm__ volatile("xor %%ecx, %%ecx; mov $1, %%eax; cdq; idiv %%ecx" ::: "eax", "ecx", "edx"); }
    else if (!strcmp(how, "priv")) { __asm__ volatile("cli"); }
    else if (!strcmp(how, "badptr")) { long r = write(1, (void *)0x1000, 16); printf("write() with a bad pointer returned %d\n", (int)r); return 0; }
    puts("crash: still alive?!");
    return 0;
}
