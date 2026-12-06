#pragma once
#include <stdint.h>
#include "boot.h"
#define PAGE 4096ull
void     pmm_init(const struct bootinfo *bi);   /* E820 map -> bitmap of free 4 KiB frames */
uint64_t pmm_alloc(void);                       /* physical address of a free frame, 0 if out of memory (not zeroed) */
uint64_t pmm_alloc_zero(void);
void     pmm_free(uint64_t pa);
unsigned long pmm_free_pages(void);
unsigned long pmm_total_pages(void);            /* usable frames handed to the allocator */
