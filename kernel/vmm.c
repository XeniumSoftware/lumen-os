#include "vmm.h"
#include "lib.h"
#include "boot.h"

static uint64_t kpml4;
static inline uint64_t *tbl(uint64_t pa) { return (uint64_t *)P2V(pa); }
static inline uint64_t rd_cr3(void) { uint64_t v; asm volatile("mov %%cr3, %0" : "=r"(v)); return v; }

void vm_init(void) { kpml4 = rd_cr3() & ~0xFFFull; }
uint64_t vm_kernel_pml4(void) { return kpml4; }

uint64_t vm_new(void) {
    uint64_t p = pmm_alloc_zero();
    if (!p) return 0;
    uint64_t *t = tbl(p), *k = tbl(kpml4);
    t[0] = k[0]; t[511] = k[511];
    return p;
}

static uint64_t *walk(uint64_t pml4, uint64_t va, int create) {
    uint64_t *t = tbl(pml4);
    for (int lvl = 39; lvl > 12; lvl -= 9) {
        uint64_t *e = &t[(va >> lvl) & 511];
        if (!(*e & PTE_P)) {
            if (!create) return 0;
            uint64_t n = pmm_alloc_zero();
            if (!n) return 0;
            *e = n | PTE_P | PTE_W | PTE_U;
        }
        t = tbl(*e & 0x000FFFFFFFFFF000ull);
    }
    return &t[(va >> 12) & 511];
}

int vm_map(uint64_t pml4, uint64_t va, uint64_t pa, uint64_t flags) {
    uint64_t *e = walk(pml4, va, 1);
    if (!e) return -1;
    *e = (pa & 0x000FFFFFFFFFF000ull) | flags | PTE_P;
    asm volatile("invlpg (%0)" :: "r"(va) : "memory");
    return 0;
}
int vm_alloc(uint64_t pml4, uint64_t va, uint64_t flags) {
    uint64_t *e = walk(pml4, va, 1);
    if (!e) return -1;
    if (*e & PTE_P) return 0;
    uint64_t f = pmm_alloc_zero();
    if (!f) return -1;
    *e = f | flags | PTE_P;
    asm volatile("invlpg (%0)" :: "r"(va) : "memory");
    return 0;
}
uint64_t vm_lookup(uint64_t pml4, uint64_t va, uint64_t *flags) {
    uint64_t *e = walk(pml4, va, 0);
    if (!e || !(*e & PTE_P)) return 0;
    if (flags) *flags = *e & 0xFFF;
    return (*e & 0x000FFFFFFFFFF000ull) | (va & 0xFFF);
}

/* free the user half: PML4[0..255] -> PDPT -> PD -> PT -> frames */
static void free_level(uint64_t pa, int level) {       /* level 3 = PDPT, 2 = PD, 1 = PT */
    uint64_t *t = tbl(pa);
    for (int i = 0; i < 512; i++) {
        if (!(t[i] & PTE_P)) continue;
        uint64_t child = t[i] & 0x000FFFFFFFFFF000ull;
        if (level > 1) free_level(child, level - 1); else pmm_free(child);
    }
    pmm_free(pa);
}
void vm_destroy(uint64_t pml4) {
    uint64_t *t = tbl(pml4);
    for (int i = 1; i < 511; i++) if (t[i] & PTE_P) free_level(t[i] & 0x000FFFFFFFFFF000ull, 3);
    pmm_free(pml4);
}

static int clone_level(uint64_t src, uint64_t dst, int level) {
    uint64_t *s = tbl(src), *d = tbl(dst);
    for (int i = 0; i < 512; i++) {
        if (!(s[i] & PTE_P)) continue;
        uint64_t n = pmm_alloc();
        if (!n) return -1;
        uint64_t sc = s[i] & 0x000FFFFFFFFFF000ull;
        if (level > 1) { memset(tbl(n), 0, PAGE); d[i] = n | (s[i] & 0xFFF); if (clone_level(sc, n, level - 1)) return -1; }
        else { memcpy(tbl(n), tbl(sc), PAGE); d[i] = n | (s[i] & 0xFFF); }
    }
    return 0;
}
uint64_t vm_clone(uint64_t src) {
    uint64_t dst = vm_new();
    if (!dst) return 0;
    uint64_t *s = tbl(src), *d = tbl(dst);
    for (int i = 1; i < 511; i++) {
        if (!(s[i] & PTE_P)) continue;
        uint64_t n = pmm_alloc_zero();
        if (!n) { vm_destroy(dst); return 0; }
        d[i] = n | (s[i] & 0xFFF);
        if (clone_level(s[i] & 0x000FFFFFFFFFF000ull, n, 3)) { vm_destroy(dst); return 0; }
    }
    return dst;
}

int vm_user_ok(uint64_t pml4, uint64_t va, size_t len, int write) {
    if (va < USER_MIN || va >= USER_LIMIT || len > USER_LIMIT || va + len > USER_LIMIT) return 0;
    if (!len) return 1;
    for (uint64_t a = va & ~0xFFFull; a < va + len; a += PAGE) {
        uint64_t f;
        if (!vm_lookup(pml4, a, &f) || !(f & PTE_U) || (write && !(f & PTE_W))) return 0;
    }
    return 1;
}
