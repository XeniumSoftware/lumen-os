#pragma once
#include <stdint.h>
#include <stddef.h>
#include "pmm.h"
#define PTE_P  1ull
#define PTE_W  2ull
#define PTE_U  4ull
/* User space is PML4 slot 1 (512 GiB .. 1 TiB). Slot 0 (identity map of low memory/MMIO) and slot 511 (kernel) are shared
 * by every address space and are supervisor-only. Programs are linked at USER_BASE with -mcmodel=large. */
#define USER_BASE  0x0000008000400000ull
#define USER_TOP   0x0000008080000000ull          /* top of the user stack */
#define USER_MIN   0x0000008000000000ull
#define USER_LIMIT 0x0000010000000000ull
void     vm_init(void);                            /* remember the boot PML4 as the kernel's */
uint64_t vm_kernel_pml4(void);
uint64_t vm_new(void);                             /* kernel half + empty user half; phys of the new PML4 */
void     vm_destroy(uint64_t pml4);                /* free every user page and table, and the PML4 itself */
int      vm_map(uint64_t pml4, uint64_t va, uint64_t pa, uint64_t flags);
int      vm_alloc(uint64_t pml4, uint64_t va, uint64_t flags);
uint64_t vm_clone(uint64_t src);                   /* deep copy of the user half; 0 if out of memory */
uint64_t vm_lookup(uint64_t pml4, uint64_t va, uint64_t *flags);
int      vm_user_ok(uint64_t pml4, uint64_t va, size_t len, int write);
static inline void vm_switch(uint64_t pml4) { asm volatile("mov %0, %%cr3" :: "r"(pml4) : "memory"); }
