/* Processes, scheduler, fork/exec/wait. Policy: round robin; user mode is preempted by the 100 Hz timer,
 * kernel mode never is (the kernel is not re-entrant). pid 0 is the kernel task running the GUI loop. */
#include "proc.h"
#include "vmm.h"
#include "lib.h"
#include "boot.h"
#include "input.h"
#include "shell.h"
#include "wm.h"

extern void ret_to_user(void);
extern void ctx_switch(uint64_t *save, uint64_t next);

static struct proc procs[MAXPROC];
struct proc *cur;
static int nextpid = 1;
static uint64_t active_cr3;

static void set_cr3(uint64_t p) { if (p != active_cr3) { vm_switch(p); active_cr3 = p; } }

void proc_init(void) {
    memset(procs, 0, sizeof procs);
    procs[0].pid = 0; procs[0].state = PS_RUN; procs[0].pml4 = vm_kernel_pml4();
    strcpy(procs[0].name, "kernel");
    cur = &procs[0]; active_cr3 = procs[0].pml4;
}

/* ---------- open files ---------- */
struct file *file_new(int kind, struct vnode *vn, int flags) {
    struct file *f = kmalloc(sizeof *f);
    if (!f) return 0;
    memset(f, 0, sizeof *f); f->kind = kind; f->vn = vn; f->flags = flags; f->refs = 1;
    return f;
}
void file_put(struct file *f) { if (f && --f->refs <= 0) kfree(f); }
int fd_alloc(struct file *f) {
    for (int i = 0; i < MAXFD; i++) if (!cur->fd[i]) { cur->fd[i] = f; return i; }
    return -1;
}

/* ---------- helpers ---------- */
static struct proc *find(int pid) {
    for (int i = 0; i < MAXPROC; i++) if (procs[i].state != PS_FREE && procs[i].pid == pid) return &procs[i];
    return 0;
}
static struct proc *alloc_proc(void) {
    for (int i = 1; i < MAXPROC; i++) if (procs[i].state == PS_FREE && !procs[i].kstack) {
        memset(&procs[i], 0, sizeof procs[i]);
        procs[i].pid = nextpid++;
        return &procs[i];
    }
    return 0;
}
static void free_slot(struct proc *p) { kfree(p->kstack); memset(p, 0, sizeof *p); }

static void build_stack(struct proc *p, const struct regs *r) {
    uint64_t *top = (uint64_t *)(p->kstack + KSTACK_SZ);
    struct regs *f = (struct regs *)((uint8_t *)top - sizeof *f);
    *f = *r;
    uint64_t *s = (uint64_t *)f;
    *--s = (uint64_t)(uintptr_t)ret_to_user;      /* where ctx_switch "returns" to */
    *--s = 0x2;                                   /* rflags (interrupts stay off until iretq) */
    for (int i = 0; i < 6; i++) *--s = 0;         /* rbx rbp r12-r15 */
    p->krsp = (uint64_t)(uintptr_t)s;
}

static void set_name(struct proc *p, const char *path) {
    const char *b = path;
    for (const char *s = path; *s; s++) if (*s == '/') b = s + 1;
    size_t n = strlen(b); if (n > sizeof p->name - 1) n = sizeof p->name - 1;
    memcpy(p->name, b, n); p->name[n] = 0;
}

#define USTACK_PAGES 16
static void put_user(uint64_t pml4, uint64_t va, const void *src, size_t n) {
    const uint8_t *s = src;
    while (n) {
        uint64_t pa = vm_lookup(pml4, va, 0);
        size_t k = PAGE - (va & 0xFFF); if (k > n) k = n;
        memcpy(P2V(pa), s, k);
        va += k; s += k; n -= k;
    }
}
int user_stack_setup(uint64_t pml4, int argc, char **argv, uint64_t *sp_out, uint64_t *argv_va) {
    for (int i = 0; i < USTACK_PAGES; i++) if (vm_alloc(pml4, USER_TOP - (uint64_t)(i + 1) * PAGE, PTE_W | PTE_U)) return -1;
    if (argc > 16) argc = 16;
    uint64_t sp = USER_TOP, ptrs[17];
    for (int i = argc - 1; i >= 0; i--) { size_t l = strlen(argv[i]) + 1; sp -= l; put_user(pml4, sp, argv[i], l); ptrs[i] = sp; }
    ptrs[argc] = 0;
    sp &= ~15ull;
    sp -= (uint64_t)(argc + 1) * 8;
    put_user(pml4, sp, ptrs, (size_t)(argc + 1) * 8);
    *argv_va = sp;
    *sp_out = (sp - 64) & ~15ull;
    return 0;
}

/* ---------- scheduler ---------- */
void proc_tick(void) {
    unsigned long now = timer_ticks();
    for (int i = 1; i < MAXPROC; i++) {
        struct proc *p = &procs[i];
        if (p->state == PS_BLOCK && p->wkind == WK_SLEEP && now >= p->wake_tick) { p->state = PS_RUN; p->wkind = WK_NONE; }
    }
}
void schedule(void) {
    proc_tick();
    int me = (int)(cur - procs);
    for (int i = 1; i <= MAXPROC; i++) {
        struct proc *n = &procs[(me + i) % MAXPROC];
        if (n->state != PS_RUN) continue;
        if (n == cur) return;
        struct proc *prev = cur;
        cur = n;
        if (n->kstack) tss_set_rsp0((uint64_t)(uintptr_t)n->kstack + KSTACK_SZ);
        set_cr3(n->pml4);
        ctx_switch(&prev->krsp, n->krsp);
        return;
    }
}
void sched_preempt(void) { schedule(); }
void proc_yield(void) { schedule(); }
int  proc_has_ready(void) { for (int i = 1; i < MAXPROC; i++) if (procs[i].state == PS_RUN) return 1; return 0; }
void proc_wake_tty(void) {
    for (int i = 1; i < MAXPROC; i++) if (procs[i].state == PS_BLOCK && procs[i].wkind == WK_TTY) { procs[i].state = PS_RUN; procs[i].wkind = WK_NONE; }
}
void proc_block_tty(void) { cur->state = PS_BLOCK; cur->wkind = WK_TTY; schedule(); }
int  proc_sleep(unsigned ms) {
    if (!ms) { schedule(); return 0; }
    cur->wake_tick = timer_ticks() + (ms + 9) / 10;
    cur->state = PS_BLOCK; cur->wkind = WK_SLEEP;
    schedule();
    return 0;
}

/* ---------- lifetime ---------- */
static void zombify(struct proc *p, int code) {
    for (int i = 0; i < MAXFD; i++) { file_put(p->fd[i]); p->fd[i] = 0; }
    for (int i = 0; i < MAXPROC; i++) if (procs[i].state != PS_FREE && procs[i].ppid == p->pid && &procs[i] != p) procs[i].ppid = 0;
    if (p->pml4) {
        if (p == cur) set_cr3(vm_kernel_pml4());
        vm_destroy(p->pml4);
        p->pml4 = 0;
    }
    p->exit_code = code; p->state = PS_ZOMBIE; p->wkind = WK_NONE;
    struct proc *par = find(p->ppid);
    if (par && par != p && par->state == PS_BLOCK && par->wkind == WK_CHILD) { par->state = PS_RUN; par->wkind = WK_NONE; }
}
void proc_exit(int code) {
    zombify(cur, code);
    schedule();
    for (;;) asm volatile("hlt");                 /* not reached: a zombie is never scheduled again */
}

int proc_wait(int pid, int *status) {
    for (;;) {
        int have = 0;
        for (int i = 1; i < MAXPROC; i++) {
            struct proc *q = &procs[i];
            if (q->state == PS_FREE || q->ppid != cur->pid || (pid > 0 && q->pid != pid)) continue;
            have = 1;
            if (q->state == PS_ZOMBIE) { int id = q->pid; if (status) *status = q->exit_code; free_slot(q); return id; }
        }
        if (!have) return -1;
        cur->state = PS_BLOCK; cur->wkind = WK_CHILD;
        schedule();
    }
}
int proc_reap(int pid, int *status) {
    struct proc *q = find(pid);
    if (!q || q->ppid != 0 || q->state != PS_ZOMBIE) return 0;
    if (status) *status = q->exit_code;
    free_slot(q);
    return 1;
}
void proc_reap_orphans(void) {
    for (int i = 1; i < MAXPROC; i++) if (procs[i].state == PS_ZOMBIE && procs[i].ppid == 0 && procs[i].pid != 0) {
        extern int shell_fg_pid(void);
        if (procs[i].pid != shell_fg_pid()) free_slot(&procs[i]);
    }
}

int proc_kill(int pid) {
    struct proc *p = find(pid);
    if (!p || pid <= 0) return -1;
    if (p == cur) proc_exit(130);
    if (p->state != PS_ZOMBIE) zombify(p, 130);
    return 0;
}
void proc_interrupt(int pid) {
    struct proc *t = find(pid);
    for (;;) {                                    /* innermost = newest descendant */
        struct proc *c = 0;
        for (int i = 1; i < MAXPROC; i++) if (procs[i].state != PS_FREE && procs[i].state != PS_ZOMBIE && t && procs[i].ppid == t->pid && (!c || procs[i].pid > c->pid)) c = &procs[i];
        if (!c) break;
        t = c;
    }
    if (t && t->state != PS_ZOMBIE) zombify(t, 130);
}

static void hex(char *o, uint64_t v) { o[0] = '0'; o[1] = 'x'; for (int i = 0; i < 16; i++) o[2 + i] = "0123456789abcdef"[(v >> (60 - 4 * i)) & 15]; o[18] = 0; }
void proc_fault(unsigned long vec, unsigned long err, unsigned long rip, unsigned long cr2) {
    char a[20], b[20], n[24];
    hex(a, rip); hex(b, cr2); utoa_dec((unsigned long)cur->pid, n);
    term_putn("\n[pid ", 6); term_putn(n, strlen(n)); term_putn(" ", 1); term_putn(cur->name, strlen(cur->name));
    if (vec == 14) { term_putn("] segmentation fault at ", 24); term_putn(b, strlen(b)); }
    else { term_putn("] fault (vector ", 16); utoa_dec(vec, n); term_putn(n, strlen(n)); term_putn(")", 1); }
    term_putn(" rip=", 5); term_putn(a, strlen(a)); term_putn("\n", 1);
    serial_puts("lumen: user fault pid "); utoa_dec((unsigned long)cur->pid, n); serial_puts(n); serial_puts("\n");
    (void)err;
    wm_invalidate();
    proc_exit(139);
}

/* ---------- creating processes ---------- */
static void init_fds(struct proc *p) {
    struct file *t = file_new(FK_TTY, 0, 0);
    if (!t) return;
    t->refs = 3;
    p->fd[0] = p->fd[1] = p->fd[2] = t;
}

int proc_spawn(struct vnode *prog, int argc, char **argv, struct vnode *cwd) {
    if (!prog || prog->type != VF || !elf_check((const uint8_t *)prog->data, prog->size)) return -1;
    struct proc *p = alloc_proc();
    if (!p) return -2;
    uint64_t entry, brk, sp, av;
    p->pml4 = vm_new();
    p->kstack = kmalloc(KSTACK_SZ);
    if (!p->pml4 || !p->kstack || elf_load(p->pml4, (const uint8_t *)prog->data, prog->size, &entry, &brk) ||
        user_stack_setup(p->pml4, argc, argv, &sp, &av)) {
        if (p->pml4) vm_destroy(p->pml4);
        kfree(p->kstack); memset(p, 0, sizeof *p);
        return -3;
    }
    struct regs r; memset(&r, 0, sizeof r);
    r.rip = entry; r.rsp = sp; r.rdi = (uint64_t)argc; r.rsi = av; r.rflags = 0x202; r.cs = 0x23; r.ss = 0x1B;
    build_stack(p, &r);
    p->ppid = 0; p->brk = brk; p->cwd = cwd;
    set_name(p, argc ? argv[0] : prog->name);
    init_fds(p);
    int pid = p->pid;
    p->state = PS_RUN;
    return pid;
}

int proc_fork(struct regs *r) {
    struct proc *p = alloc_proc();
    if (!p) return -1;
    p->pml4 = vm_clone(cur->pml4);
    p->kstack = kmalloc(KSTACK_SZ);
    if (!p->pml4 || !p->kstack) {
        if (p->pml4) vm_destroy(p->pml4);
        kfree(p->kstack); memset(p, 0, sizeof *p);
        return -1;
    }
    struct regs c = *r; c.rax = 0;
    build_stack(p, &c);
    p->ppid = cur->pid; p->brk = cur->brk; p->cwd = cur->cwd;
    memcpy(p->name, cur->name, sizeof p->name);
    for (int i = 0; i < MAXFD; i++) if ((p->fd[i] = cur->fd[i])) cur->fd[i]->refs++;
    int pid = p->pid;
    p->state = PS_RUN;
    return pid;
}

int proc_exec(struct regs *r, struct vnode *prog, int argc, char **argv) {
    if (!prog || prog->type != VF || !elf_check((const uint8_t *)prog->data, prog->size)) return -1;
    uint64_t pml4 = vm_new(), entry, brk, sp, av;
    if (!pml4) return -1;
    if (elf_load(pml4, (const uint8_t *)prog->data, prog->size, &entry, &brk) || user_stack_setup(pml4, argc, argv, &sp, &av)) {
        vm_destroy(pml4);
        return -1;
    }
    uint64_t old = cur->pml4;
    cur->pml4 = pml4; set_cr3(pml4);
    vm_destroy(old);                              /* the old image is gone; there is no way back from here */
    cur->brk = brk;
    set_name(cur, argc ? argv[0] : prog->name);
    memset(r, 0, 15 * 8);
    r->rip = entry; r->rsp = sp; r->rdi = (uint64_t)argc; r->rsi = av; r->rflags = 0x202; r->cs = 0x23; r->ss = 0x1B;
    return 0;
}

int proc_count(void) { int n = 0; for (int i = 0; i < MAXPROC; i++) if (procs[i].state != PS_FREE) n++; return n; }
void proc_list(struct psinfo *out, int max, int *n) {
    int k = 0;
    for (int i = 0; i < MAXPROC && k < max; i++) {
        struct proc *p = &procs[i];
        if (p->state == PS_FREE) continue;
        out[k].pid = p->pid; out[k].ppid = p->ppid;
        out[k].state = p->state == PS_ZOMBIE ? 3 : p->state == PS_BLOCK ? 2 : 1;
        memcpy(out[k].name, p->name, sizeof p->name);
        k++;
    }
    *n = k;
}
