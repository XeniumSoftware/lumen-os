/* Static ELF64 (x86-64, ET_EXEC) loader: maps PT_LOAD segments into a fresh address space. */
#include "proc.h"
#include "vmm.h"
#include "lib.h"
#include "boot.h"

struct ehdr { uint8_t id[16]; uint16_t type, machine; uint32_t version; uint64_t entry, phoff, shoff;
              uint32_t flags; uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } __attribute__((packed));
struct phdr { uint32_t type, flags; uint64_t off, vaddr, paddr, filesz, memsz, align; } __attribute__((packed));

int elf_check(const uint8_t *img, size_t len) {
    if (len < sizeof(struct ehdr)) return 0;
    const struct ehdr *h = (const void *)img;
    return !memcmp(h->id, "\x7f" "ELF", 4) && h->id[4] == 2 && h->id[5] == 1 && h->type == 2 && h->machine == 62 &&
           h->phentsize == sizeof(struct phdr) && h->phnum > 0 && h->phnum <= 16 &&
           h->phoff <= len && (uint64_t)h->phnum * sizeof(struct phdr) <= len - h->phoff;
}

int elf_load(uint64_t pml4, const uint8_t *img, size_t len, uint64_t *entry, uint64_t *brk) {
    if (!elf_check(img, len)) return -1;
    const struct ehdr *h = (const void *)img;
    const struct phdr *ph = (const void *)(img + h->phoff);
    uint64_t top = 0;
    for (int i = 0; i < h->phnum; i++) {
        if (ph[i].type != 1) continue;                                     /* PT_LOAD */
        uint64_t va = ph[i].vaddr, fs = ph[i].filesz, ms = ph[i].memsz;
        if (ms < fs || va < USER_BASE || ms > (1ull << 30) || va + ms > USER_TOP - (4ull << 20)) return -1;
        if (ph[i].off > len || fs > len - ph[i].off) return -1;
        for (uint64_t a = va & ~0xFFFull; a < va + ms; a += PAGE)
            if (vm_alloc(pml4, a, PTE_W | PTE_U)) return -1;
        for (uint64_t k = 0; k < fs;) {                                    /* copy page by page through the direct map */
            uint64_t pa = vm_lookup(pml4, va + k, 0);
            uint64_t n = PAGE - ((va + k) & 0xFFF); if (n > fs - k) n = fs - k;
            memcpy(P2V(pa), img + ph[i].off + k, n);
            k += n;
        }
        if (va + ms > top) top = va + ms;
    }
    if (!top || h->entry < USER_BASE || h->entry >= top) return -1;
    *entry = h->entry;
    *brk = (top + PAGE - 1) & ~(PAGE - 1);
    return 0;
}
