#include "ulib.h"
static int counter = 100;
int main(void) {
    printf("forktest: parent pid %d, counter = %d\n", getpid(), counter);
    int kids[3];
    for (int i = 0; i < 3; i++) {
        int pid = fork();
        if (pid < 0) { puts("fork failed"); return 1; }
        if (pid == 0) {                                   /* child: own copy of memory */
            counter += i + 1;
            printf("  child %d (pid %d): counter = %d\n", i, getpid(), counter);
            msleep(100 * (3 - i));
            if (i == 2) { char *args[] = { "hello", "(exec'd by forktest)", 0 }; exec("/bin/hello", args); puts("exec failed"); }
            exit(10 + i);
        }
        kids[i] = pid;
    }
    for (int i = 0; i < 3; i++) {
        int st = -1, pid = wait(-1, &st);
        printf("  reaped pid %d, exit status %d\n", pid, st);
    }
    printf("forktest: parent counter is still %d (address spaces are separate)\n", counter);
    return 0;
}
