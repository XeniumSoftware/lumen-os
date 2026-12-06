/* Physical page allocator: one bit per 4 KiB frame (set = in use), seeded from the BIOS E820 map.
 * Everything below the end of the kernel heap (low 1 MiB, kernel image, bss, heap) is kept reserved. */
#include "pmm.h"
#include "lib.h"

#define MAXFRAMES (1u << 20)                    /* tracks the first 4 GiB */
static uint32_t bitmap[MAXFRAMES / 32];
static unsigned long nfree, ntotal, hint;

static void mark(uint32_t f, int used) {
    uint32_t m = 1u << (f & 31);
    if (used) { if (!(bitmap[f >> 5] & m)) { bitmap[f >> 5] |= m; nfree--; } }
    else      { if (  bitmap[f >> 5] & m ) { bitmap[f >> 5] &= ~m; nfree++; } }
}

void pmm_init(const struct bootinfo *bi) {
    memset(bitmap, 0xFF, sizeof bitmap);
    nfree = 0;
    for (uint32_t i = 0; i < bi->mmap_count && i < 64; i++) {
        const struct e820 *e = &bi->mmap[i];
        if (e->type != 1) continue;
        uint64_t s = (e->base + PAGE - 1) & ~(PAGE - 1), t = (e->base + e->len) & ~(PAGE - 1);
        if (t > (uint64_t)MAXFRAMES * PAGE) t = (uint64_t)MAXFRAMES * PAGE;
        for (uint64_t a = s; a < t; a += PAGE) {
            uint32_t f = (uint32_t)(a / PAGE);
            bitmap[f >> 5] &= ~(1u << (f & 31)); nfree++;
        }
    }
    uint64_t kend = (KV2P(heap_end()) + PAGE - 1) & ~(PAGE - 1);     /* reserve everything the kernel owns */
    for (uint64_t a = 0; a < kend; a += PAGE) mark((uint32_t)(a / PAGE), 1);
    ntotal = nfree; hint = (unsigned long)(kend / PAGE);
}

uint64_t pmm_alloc(void) {
    for (unsigned long n = 0; n < MAXFRAMES; n++) {
        unsigned long f = (hint + n) % MAXFRAMES;
        if (!(bitmap[f >> 5] & (1u << (f & 31)))) { mark((uint32_t)f, 1); hint = f + 1; return (uint64_t)f * PAGE; }
    }
    return 0;
}
uint64_t pmm_alloc_zero(void) {
    uint64_t p = pmm_alloc();
    if (p) memset(P2V(p), 0, PAGE);
    return p;
}
void pmm_free(uint64_t pa) {
    uint32_t f = (uint32_t)(pa / PAGE);
    if (!pa || f >= MAXFRAMES) return;
    mark(f, 0);
    if (f < hint) hint = f;
}
unsigned long pmm_free_pages(void) { return nfree; }
unsigned long pmm_total_pages(void) { return ntotal; }
