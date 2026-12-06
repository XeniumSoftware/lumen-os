/* Cache attributes for the boot identity map (2 MiB pages). Real hardware needs device registers uncached and
 * wants the framebuffer write-combining; emulators ignore this, which is why it is easy to miss. 64-bit only. */
#include "mem.h"
#ifdef __x86_64__
static uint64_t *pd_entry(uint64_t phys) {
    uint64_t cr3; asm volatile("mov %%cr3, %0" : "=r"(cr3));
    uint64_t *pml4 = (uint64_t *)(cr3 & ~0xFFFull);
    if (!(pml4[0] & 1)) return 0;
    uint64_t *pdpt = (uint64_t *)(pml4[0] & ~0xFFFull);
    if (phys >> 39 || !(pdpt[(phys >> 30) & 511] & 1) || (pdpt[(phys >> 30) & 511] & 0x80)) return 0;
    uint64_t *pd = (uint64_t *)(pdpt[(phys >> 30) & 511] & ~0xFFFull);
    uint64_t *e = &pd[(phys >> 21) & 511];
    return (*e & 0x80) ? e : 0;                                         /* only 2 MiB leaf entries */
}
static void flush(void) { uint64_t c; asm volatile("mov %%cr3, %0; mov %0, %%cr3" : "=r"(c) :: "memory"); }
static void set_bits(uint64_t phys, uint64_t len, uint64_t bits) {
    for (uint64_t a = phys & ~0x1FFFFFull; a < phys + len; a += 0x200000) { uint64_t *e = pd_entry(a); if (e) *e = (*e & ~0x18ull) | bits; }
    flush();
}
void mem_uncached(uint64_t phys, uint64_t len) { if (phys >= 0x100000000ull) return; set_bits(phys, len, 0x10); }           /* PCD */
void mem_writecombine(uint64_t phys, uint64_t len) {
    uint32_t lo, hi; asm volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0x277));
    lo = (lo & ~(0xFFu << 8)) | (0x01u << 8);                           /* PAT entry 1 (PWT=1) = write-combining */
    asm volatile("wrmsr" :: "a"(lo), "d"(hi), "c"(0x277));
    set_bits(phys, len, 0x08);                                           /* PWT selects PAT entry 1 */
}
#else
void mem_uncached(uint64_t phys, uint64_t len) { (void)phys; (void)len; }
void mem_writecombine(uint64_t phys, uint64_t len) { (void)phys; (void)len; }
#endif
