#pragma once
#include <stdint.h>
void mem_uncached(uint64_t phys, uint64_t len);       /* device registers: bypass the CPU cache */
void mem_writecombine(uint64_t phys, uint64_t len);   /* framebuffer: much faster writes on real hardware */
