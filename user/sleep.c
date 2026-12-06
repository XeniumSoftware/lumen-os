#include "ulib.h"
int main(int argc, char **argv) {
    unsigned s = 0;
    if (argc > 1) for (const char *p = argv[1]; *p >= '0' && *p <= '9'; p++) s = s * 10 + (*p - '0');
    msleep(s * 1000);
    return 0;
}
