#include "ulib.h"
int main(int argc, char **argv) {
    char buf[512];
    if (argc < 2) {                          /* no files: copy stdin to stdout until Ctrl+D */
        long n;
        while ((n = read(0, buf, sizeof buf)) > 0) write(1, buf, n);
        return 0;
    }
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        int fd = open(argv[i], O_RDONLY);
        if (fd < 0) { printf("cat: %s: cannot open\n", argv[i]); rc = 1; continue; }
        long n;
        while ((n = read(fd, buf, sizeof buf)) > 0) write(1, buf, n);
        close(fd);
    }
    return rc;
}
