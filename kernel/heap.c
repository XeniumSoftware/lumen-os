#include "lib.h"
/* First-fit heap with split + coalesce, placed right after the kernel image. */
#define HEAP_SZ (32u * 1024 * 1024)
struct blk { size_t sz; struct blk *next; int free; } __attribute__((aligned(16)));
extern char __bss_end[];
static struct blk *head;
uintptr_t heap_end(void) { return (uintptr_t)head + HEAP_SZ; }
static size_t used, total;

void heap_init(void) {
    uintptr_t s = ((uintptr_t)__bss_end + 4095) & ~(uintptr_t)4095;
    head = (struct blk *)s;
    head->sz = HEAP_SZ - sizeof(struct blk); head->next = 0; head->free = 1;
    total = HEAP_SZ; used = 0;
}
void *kmalloc(size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (!n) n = 16;
    for (struct blk *b = head; b; b = b->next) {
        if (!b->free || b->sz < n) continue;
        if (b->sz >= n + sizeof(struct blk) + 16) {
            struct blk *r = (struct blk *)((char *)(b + 1) + n);
            r->sz = b->sz - n - sizeof(struct blk); r->next = b->next; r->free = 1;
            b->sz = n; b->next = r;
        }
        b->free = 0; used += b->sz;
        return b + 1;
    }
    return 0;
}
void kfree(void *p) {
    if (!p) return;
    struct blk *b = (struct blk *)p - 1;
    if (b->free) return;
    b->free = 1; used -= b->sz;
    for (struct blk *c = head; c; c = c->next)
        while (c->free && c->next && c->next->free) { c->sz += sizeof(struct blk) + c->next->sz; c->next = c->next->next; }
}
void heap_stats(size_t *u, size_t *t) { *u = used; *t = total; }
