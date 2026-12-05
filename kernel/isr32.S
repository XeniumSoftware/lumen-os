/* 32-bit interrupt stubs */
.code32
.section .text
.macro EXC n, haserr
.global isr\n
isr\n:
.if \haserr == 0
    pushl $0
.endif
    pushl $\n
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
    mov %cr2, %eax
    push %eax            /* cr2 */
    pushl 12(%esp)       /* eip */
    pushl 12(%esp)       /* err */
    pushl 12(%esp)       /* vec */
    call exc_handler
1:  cli
    hlt
    jmp 1b

.macro IRQ name, func
.global \name
\name:
    pusha
    call \func
    popa
    iret
.endm
IRQ isr_irq0, irq_timer
IRQ isr_irq1, irq_keyboard
IRQ isr_irq12, irq_mouse
IRQ isr_spurious, irq_spurious

.global isr_table
.section .rodata
.align 4
isr_table:
.irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    .long isr\n
.endr
.section .note.GNU-stack,"",@progbits
