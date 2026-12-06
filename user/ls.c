#include "ulib.h"
int main(int argc, char **argv) {
    int lng = 0; const char *path = ".";
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "-l")) lng = 1; else path = argv[i]; }
    struct dirent e;
    int n = 0;
    for (int i = 0; ; i++) {
        int r = readdir(path, i, &e);
        if (r < 0) { printf("ls: %s: not a directory\n", path); return 1; }
        if (!r) break;
        if (lng) printf("%c %6u  %s\n", e.type == 2 ? 'd' : e.type == 3 ? 'c' : '-', e.size, e.name);
        else printf("%s%s  ", e.name, e.type == 2 ? "/" : "");
        n++;
    }
    if (!lng) write(1, "\n", 1);
    return 0;
}
