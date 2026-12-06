/* A tiny shell that lives entirely in user space: fork + exec + wait. */
#include "ulib.h"
int main(void) {
    puts("Lumen user-mode shell (fork/exec/wait).  Programs live in /bin.  'exit' or Ctrl+D leaves.");
    char line[128];
    for (;;) {
        printf("sh$ ");
        int n = readline(line, sizeof line);
        if (n < 0) { write(1, "\n", 1); return 0; }
        char *argv[16]; int argc = 0;
        for (char *p = line; *p && argc < 15; ) {
            while (*p == ' ') p++;
            if (!*p) break;
            argv[argc++] = p;
            while (*p && *p != ' ') p++;
            if (*p) *p++ = 0;
        }
        argv[argc] = 0;
        if (!argc) continue;
        if (!strcmp(argv[0], "exit")) return 0;
        if (!strcmp(argv[0], "cd")) { if (argc > 1 && chdir(argv[1])) puts("cd: no such directory"); continue; }
        if (!strcmp(argv[0], "pwd")) { char b[128]; getcwd(b, sizeof b); puts(b); continue; }
        int pid = fork();
        if (pid == 0) { exec(argv[0], argv); printf("sh: %s: command not found\n", argv[0]); exit(127); }
        int st = 0; wait(pid, &st);
        if (st) printf("[status %d]\n", st);
    }
}
