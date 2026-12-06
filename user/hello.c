#include "ulib.h"
int main(int argc, char **argv) {
    unsigned cs; __asm__ volatile("mov %%cs, %0" : "=r"(cs));
    printf("Hello from user mode!  pid %d, parent %d, CPU ring %d\n", getpid(), getppid(), cs & 3);
    for (int i = 0; i < argc; i++) printf("  argv[%d] = %s\n", i, argv[i]);
    return 0;
}
