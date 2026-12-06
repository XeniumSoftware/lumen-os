/* Interrupt stubs: exceptions 0-31, IRQ1 (keyboard), IRQ12 (mouse). */
.section .text
.macro EXC n, haserr
.global isr\n
isr\n:
.if \haserr == 0
    pushq $0
.endif
    pushq $\n
    jmp exc_common
.endm
EXC 0,0
EXC 1,0
EXC 2,0
EXC 3,0
EXC 4,0
EXC 5,0
EXC 6,0
EXC 7,0
EXC 8,1
EXC 9,0
EXC 10,1
EXC 11,1
EXC 12,1
EXC 13,1
EXC 14,1
EXC 15,0
EXC 16,0
EXC 17,1
EXC 18,0
EXC 19,0
EXC 20,0
EXC 21,0
EXC 22,0
EXC 23,0
EXC 24,0
EXC 25,0
EXC 26,0
EXC 27,0
EXC 28,0
EXC 29,0
EXC 30,1
EXC 31,0

exc_common:
    mov 0(%rsp), %rdi      /* vector */
    mov 8(%rsp), %rsi      /* error code */
    mov 16(%rsp), %rdx     /* rip */
    mov %cr2, %rcx
    mov 24(%rsp), %r8      /* saved cs: user-mode fault or kernel one? */
    call exc_handler
1:  cli
    hlt
    jmp 1b

.macro IRQ name, func
.global \name
\name:
    push %rax; push %rcx; push %rdx; push %rsi; push %rdi
    push %r8;  push %r9;  push %r10; push %r11
    call \func
    pop %r11; pop %r10; pop %r9; pop %r8
    pop %rdi; pop %rsi; pop %rdx; pop %rcx; pop %rax
    iretq
.endm
/* timer: after the tick, a task interrupted in user mode may be preempted */
.global isr_irq0
isr_irq0:
    push %rax; push %rcx; push %rdx; push %rsi; push %rdi
    push %r8;  push %r9;  push %r10; push %r11
    call irq_timer
    testb $3, 80(%rsp)     /* saved CS (9 regs = 72 bytes, then rip, cs) */
    jz 1f
    call sched_preempt
1:  pop %r11; pop %r10; pop %r9; pop %r8
    pop %rdi; pop %rsi; pop %rdx; pop %rcx; pop %rax
    iretq
IRQ isr_irq1, irq_keyboard
IRQ isr_irq12, irq_mouse
IRQ isr_spurious, irq_spurious

.global isr_syscall
isr_syscall:               /* int 0x80 from ring 3: build struct regs on the kernel stack */
    push %rax; push %rcx; push %rdx; push %rbx; push %rbp; push %rsi; push %rdi
    push %r8;  push %r9;  push %r10; push %r11; push %r12; push %r13; push %r14; push %r15
    mov %rsp, %rdi
    call syscall_dispatch
.global ret_to_user
ret_to_user:               /* also the first thing a new or forked task runs */
    pop %r15; pop %r14; pop %r13; pop %r12; pop %r11; pop %r10; pop %r9; pop %r8
    pop %rdi; pop %rsi; pop %rbp; pop %rbx; pop %rdx; pop %rcx; pop %rax
    iretq

/* void ctx_switch(uint64_t *save_rsp, uint64_t new_rsp) */
.global ctx_switch
ctx_switch:
    pushfq
    push %rbx; push %rbp; push %r12; push %r13; push %r14; push %r15
    mov %rsp, (%rdi)
    mov %rsi, %rsp
    pop %r15; pop %r14; pop %r13; pop %r12; pop %rbp; pop %rbx
    popfq
    ret

.global isr_table
.section .rodata
.align 8
isr_table:
.irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    .quad isr\n
.endr
.section .note.GNU-stack,"",@progbits
