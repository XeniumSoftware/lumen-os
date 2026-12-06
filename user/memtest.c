#include "ulib.h"
int main(void) {
    struct meminfo a, b; meminfo(&a);
    unsigned char *p = sbrk(1 << 20);                      /* grow the heap by 1 MiB */
    if ((long)p < 0) { puts("memtest: sbrk failed"); return 1; }
    for (unsigned i = 0; i < (1u << 20); i++) p[i] = (unsigned char)(i * 7);
    unsigned bad = 0;
    for (unsigned i = 0; i < (1u << 20); i++) if (p[i] != (unsigned char)(i * 7)) bad++;
    meminfo(&b);
    printf("memtest: 1 MiB heap at %x, %u bad bytes, %u physical pages taken\n", (unsigned long)p, bad, (unsigned)(a.free_pages - b.free_pages));
    return bad ? 1 : 0;
}
