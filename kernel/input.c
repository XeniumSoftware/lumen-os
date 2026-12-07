#include <stdint.h>
#include "boot.h"
#include "gfx.h"
#include "input.h"
#include "keymap.h"

static inline void outb(uint16_t p, uint8_t v) { asm volatile("outb %0,%1" :: "a"(v), "Nd"(p)); }
static inline uint8_t inb(uint16_t p) { uint8_t v; asm volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static void io_wait(void) { outb(0x80, 0); }

/* ---------- GDT / IDT ---------- */
struct gdtr { uint16_t lim; uintptr_t base; } __attribute__((packed));
#ifdef __x86_64__
static uint64_t gdt[7] = { 0, 0x00AF9A000000FFFFull, 0x00CF92000000FFFFull, 0x00CFF2000000FFFFull, 0x00AFFA000000FFFFull, 0, 0 };
/* 0x08 kernel code, 0x10 kernel data, 0x18 user data, 0x20 user code (use selector|3 in ring 3), 0x28 TSS */
struct tss { uint32_t r0; uint64_t rsp0, rsp1, rsp2, r1, ist[7], r2; uint16_t r3, iomap; } __attribute__((packed));
static struct tss tss;
void tss_set_rsp0(uint64_t v) { tss.rsp0 = v; }
struct idt_ent { uint16_t lo, sel; uint8_t ist, attr; uint16_t mid; uint32_t hi, zero; } __attribute__((packed));
#else
static uint64_t gdt[3] = { 0, 0x00CF9A000000FFFFull, 0x00CF92000000FFFFull };
struct idt_ent { uint16_t lo, sel; uint8_t zero, attr; uint16_t hi; } __attribute__((packed));
#endif
static struct idt_ent idt[256];
extern void (*isr_table[32])(void);
extern void isr_irq0(void), isr_irq1(void), isr_irq12(void), isr_spurious(void);
#ifdef __x86_64__
extern void isr_syscall(void);
#endif

static void set_gate(int v, void (*fn)(void)) {
    uintptr_t a = (uintptr_t)fn;
#ifdef __x86_64__
    idt[v] = (struct idt_ent){ a & 0xFFFF, 0x08, 0, 0x8E, (a >> 16) & 0xFFFF, (uint32_t)(a >> 32), 0 };
#else
    idt[v] = (struct idt_ent){ a & 0xFFFF, 0x08, 0, 0x8E, (a >> 16) & 0xFFFF };
#endif
}

static void hex(uint64_t v) {
    char b[19] = "0x"; int n = 2;
    for (int i = 60; i >= 0; i -= 4) b[n++] = "0123456789ABCDEF"[(v >> i) & 15];
    b[n] = 0; serial_puts(b);
}
#ifdef __x86_64__
extern void proc_fault(unsigned long vec, unsigned long err, unsigned long rip, unsigned long cr2) __attribute__((noreturn));
void exc_handler(unsigned long vec, unsigned long err, unsigned long rip, unsigned long cr2, unsigned long cs) {
    if (cs & 3) proc_fault(vec, err, rip, cr2);          /* a user program misbehaved: kill it, the system carries on */
#else
void exc_handler(unsigned long vec, unsigned long err, unsigned long rip, unsigned long cr2) {
#endif
    serial_puts("lumen: EXCEPTION vec="); hex(vec); serial_puts(" err="); hex(err);
    serial_puts(" rip="); hex(rip); serial_puts(" cr2="); hex(cr2); serial_puts("\n");
}

void idt_init(void) {
    struct gdtr g = { sizeof gdt - 1, (uintptr_t)gdt };
    asm volatile("lgdt %0" :: "m"(g));
#ifdef __x86_64__
    asm volatile("pushq $0x08; lea 1f(%%rip), %%rax; pushq %%rax; lretq; 1:"
                 "mov $0x10, %%ax; mov %%ax, %%ds; mov %%ax, %%es; mov %%ax, %%ss; mov %%ax, %%fs; mov %%ax, %%gs"
                 ::: "rax", "memory");
#else
    asm volatile("ljmp $0x08, $1f; 1:"
                 "mov $0x10, %%ax; mov %%ax, %%ds; mov %%ax, %%es; mov %%ax, %%ss; mov %%ax, %%fs; mov %%ax, %%gs"
                 ::: "eax", "memory");
#endif
    for (int i = 0; i < 32; i++) set_gate(i, isr_table[i]);
    for (int i = 32; i < 48; i++) set_gate(i, isr_spurious);
    set_gate(0x20, isr_irq0);
    set_gate(0x21, isr_irq1);
    set_gate(0x2C, isr_irq12);
#ifdef __x86_64__
    set_gate(0x80, isr_syscall);
    idt[0x80].attr = 0xEE;                       /* DPL 3: user programs may "int 0x80" */
    uint64_t tb = (uint64_t)(uintptr_t)&tss, tl = sizeof tss - 1;
    gdt[5] = (tl & 0xFFFF) | ((tb & 0xFFFFFF) << 16) | (0x89ull << 40) | (((tl >> 16) & 0xF) << 48) | (((tb >> 24) & 0xFF) << 56);
    gdt[6] = tb >> 32;
    tss.iomap = sizeof tss;
    asm volatile("ltr %%ax" :: "a"(0x28));
#endif
    struct gdtr id = { sizeof idt - 1, (uintptr_t)idt };
    asm volatile("lidt %0" :: "m"(id));
    /* remap PIC: master 0x20, slave 0x28; unmask only cascade, kbd, mouse */
    outb(0x20, 0x11); io_wait(); outb(0xA0, 0x11); io_wait();
    outb(0x21, 0x20); io_wait(); outb(0xA1, 0x28); io_wait();
    outb(0x21, 0x04); io_wait(); outb(0xA1, 0x02); io_wait();
    outb(0x21, 0x01); io_wait(); outb(0xA1, 0x01); io_wait();
    outb(0x21, 0xF8);   /* IRQ0 timer + IRQ1 kbd + IRQ2 cascade open */
    outb(0xA1, 0xEF);   /* IRQ12 open */
}

/* ---------- PS/2 ---------- */
static int wait_in(void)  { for (int i = 0; i < 100000; i++) if (!(inb(0x64) & 2)) return 1; return 0; }
static int wait_out(void) { for (int i = 0; i < 100000; i++) if (inb(0x64) & 1) return 1; return 0; }
static void kbc_cmd(uint8_t c) { wait_in(); outb(0x64, c); }
static void mouse_write(uint8_t b) { kbc_cmd(0xD4); wait_in(); outb(0x60, b); wait_out(); inb(0x60); /* ACK */ }

static volatile int mx, my, mb;
static struct mev { int x, y, b; } q[128];
static volatile unsigned qh, qt;
static uint8_t pkt[3]; static int pi;
static void push_ev(void) {
    unsigned n = (qh + 1) & 127;
    if (n == qt) return;                       /* full: drop */
    q[qh] = (struct mev){ mx, my, mb }; qh = n;
}

void mouse_init(void) {
    mx = gfx_w() / 2; my = gfx_h() / 2;
    while (inb(0x64) & 1) inb(0x60);          /* flush */
    kbc_cmd(0xA8);                             /* enable aux port */
    kbc_cmd(0x20); wait_out();
    uint8_t cfg = inb(0x60);
    cfg |= 3; cfg &= ~0x20;                    /* IRQ1+IRQ12 on, aux clock on */
    kbc_cmd(0x60); wait_in(); outb(0x60, cfg);
    mouse_write(0xF6);                         /* defaults */
    mouse_write(0xF4);                         /* streaming on */
    push_ev();
    serial_puts("lumen: ps/2 mouse ready\n");
}

static volatile unsigned long ticks;
void irq_timer(void) { ticks++; outb(0x20, 0x20); }
unsigned long timer_ticks(void) { return ticks; }
void timer_init(void) {                           /* PIT channel 0, 100 Hz */
    outb(0x43, 0x36); outb(0x40, 11932 & 255); outb(0x40, 11932 >> 8);
}

static unsigned char kq[64]; static volatile unsigned kqh, kqt;
static int shift, ctrl, caps, ext;
void irq_keyboard(void) {
    uint8_t st = inb(0x64);
    if ((st & 1) && !(st & 0x20)) {
        uint8_t sc = inb(0x60);
        if (sc == 0xE0 || sc == 0xE1) ext = 1;
        else if (ext) {                            /* arrows: 0x1C-0x1F, Win: 0x80 */
            ext = 0;
            unsigned char a = 0;
            if (!(sc & 0x80)) {
                if (sc == 0x48) a = 0x1C;
                else if (sc == 0x50) a = 0x1D;
                else if (sc == 0x4B) a = 0x1E;
                else if (sc == 0x4D) a = 0x1F;
                else if (sc == 0x5B || sc == 0x5C) a = 0x80;
            }
            unsigned n = (kqh + 1) & 63;
            if (a && n != kqt) { kq[kqh] = a; kqh = n; }
        }
        else {
            int rel = sc & 0x80; sc &= 0x7F;
            if (sc == 0x2A || sc == 0x36) shift = !rel;
            else if (sc == 0x1D) ctrl = !rel;
            else if (!rel && sc == 0x3A) caps ^= 1;
            else if (!rel && sc < 58) {
                char c = shift ? km_up[sc] : km_lo[sc];
                if (caps) { if (c >= 'a' && c <= 'z') c -= 32; else if (c >= 'A' && c <= 'Z') c += 32; }
                if (ctrl && ((c | 32) >= 'a' && (c | 32) <= 'z')) c &= 31;
                unsigned n = (kqh + 1) & 63;
                if (c && n != kqt) { kq[kqh] = c; kqh = n; }
            }
        }
    }
    outb(0x20, 0x20);
}
int kbd_pending(void) { return kqh != kqt; }
int kbd_pop(char *c) {
    int r = 0;
    asm volatile("cli");
    if (kqh != kqt) { *c = kq[kqt]; kqt = (kqt + 1) & 63; r = 1; }
    asm volatile("sti");
    return r;
}
void irq_spurious(void) { outb(0xA0, 0x20); outb(0x20, 0x20); }
void irq_mouse(void) {
    while (inb(0x64) & 1) {
        uint8_t st = inb(0x64);
        if (!(st & 0x20)) break;               /* keyboard byte: leave it for IRQ1 */
        uint8_t d = inb(0x60);
        if (pi == 0 && !(d & 8)) continue;     /* resync */
        pkt[pi++] = d;
        if (pi == 3) {
            pi = 0;
            int dx = pkt[1] - ((pkt[0] << 4) & 0x100);
            int dy = pkt[2] - ((pkt[0] << 3) & 0x100);
            int x = mx + dx, y = my - dy;
            if (x < 0) x = 0;
            if (x >= gfx_w()) x = gfx_w() - 1;
            if (y < 0) y = 0;
            if (y >= gfx_h()) y = gfx_h() - 1;
            mx = x; my = y; mb = pkt[0] & 7;
            push_ev();
        }
    }
    outb(0xA0, 0x20); outb(0x20, 0x20);
}

int mouse_pending(void) { return qh != qt; }
int mouse_pop(int *x, int *y, int *b) {
    int r = 0;
    asm volatile("cli");
    if (qh != qt) { *x = q[qt].x; *y = q[qt].y; *b = q[qt].b; qt = (qt + 1) & 127; r = 1; }
    asm volatile("sti");
    return r;
}
