#include "ulib.h"
int main(void) {
    struct meminfo m; meminfo(&m);
    printf("RAM: %u MB total, %u MB free (%u pages of 4 KiB free)\n", (unsigned)(m.total_pages / 256), (unsigned)(m.free_pages / 256), (unsigned)m.free_pages);
    return 0;
}
