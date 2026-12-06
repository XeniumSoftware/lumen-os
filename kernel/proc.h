#pragma once
#include <stdint.h>
#include <stddef.h>
#include "vfs.h"
#include "abi.h"

struct regs {                       /* what isr_syscall pushes; the iretq frame is the CPU's */
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8, rdi, rsi, rbp, rbx, rdx, rcx, rax;
    uint64_t rip, cs, rflags, rsp, ss;
};

#define MAXPROC   24
#define MAXFD     16
#define KSTACK_SZ 16384
enum { PS_FREE, PS_RUN, PS_BLOCK, PS_ZOMBIE };
enum { WK_NONE, WK_CHILD, WK_TTY, WK_SLEEP };
enum { FK_NONE, FK_TTY, FK_VNODE };

struct file { int kind, flags, refs; struct vnode *vn; size_t off; };
struct proc {
    int pid, ppid, state, wkind, wpid;
    uint64_t pml4;
    uint8_t *kstack;
    uint64_t krsp;
    unsigned long wake_tick;
    int exit_code;
    uint64_t brk;
    struct file *fd[MAXFD];
    struct vnode *cwd;
    char name[24];
};
extern struct proc *cur;

void proc_init(void);
int  proc_spawn(struct vnode *prog, int argc, char **argv, struct vnode *cwd);   /* child of the kernel task; pid or <0 */
int  proc_reap(int pid, int *status);                 /* kernel task: collect a finished child, 1 if it was reaped */
void proc_reap_orphans(void);
void proc_interrupt(int pid);                         /* Ctrl+C: kill the innermost program of that job */
int  proc_has_ready(void);                            /* any user process ready to run? */
void proc_yield(void);                                /* kernel task gives the CPU to user processes */
void proc_tick(void);                                 /* wake sleepers */
void proc_wake_tty(void);
void proc_exit(int code) __attribute__((noreturn));
int  proc_count(void);
void proc_list(struct psinfo *out, int max, int *n);
void schedule(void);
void tss_set_rsp0(uint64_t v);

/* ELF */
int  elf_check(const uint8_t *img, size_t len);
int  elf_load(uint64_t pml4, const uint8_t *img, size_t len, uint64_t *entry, uint64_t *brk);

/* syscall layer helpers used by proc.c */
int  user_stack_setup(uint64_t pml4, int argc, char **argv, uint64_t *sp, uint64_t *argv_va);

int  proc_fork(struct regs *r);                                       /* child pid, or <0 */
int  proc_exec(struct regs *r, struct vnode *prog, int argc, char **argv);
int  proc_wait(int pid, int *status);                                 /* blocks; -1 if no such child */
int  proc_kill(int pid);                                              /* 0 ok */
int  proc_sleep(unsigned ms);
void proc_block_tty(void);                                            /* block the caller until a line is typed */
struct file *file_new(int kind, struct vnode *vn, int flags);
void file_put(struct file *f);
int  fd_alloc(struct file *f);                                        /* install in the lowest free slot, -1 if full */
