/* Kernel entry. Bootloader jumps here in long mode with rdi = boot info (phys 0x1000). */
.section .text.entry, "ax"
.global _start
_start:
    cli
    mov %rdi, %r12
    lea __bss_start(%rip), %rdi
    lea __bss_end(%rip), %rcx
    sub %rdi, %rcx
    xor %eax, %eax
    rep stosb
    lea stack_top(%rip), %rsp
    mov %r12, %rdi
    call kmain
1:  hlt
    jmp 1b

.section .bss
.align 16
stack_bottom: .skip 65536
stack_top:
.section .note.GNU-stack,"",@progbits
