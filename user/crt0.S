/* Program entry: the kernel passes argc in rdi and argv in rsi. */
.section .text
.global _start
_start:
    xor %ebp, %ebp
    and $-16, %rsp
    call main
    mov %eax, %edi
    xor %eax, %eax              /* SYS_EXIT */
    int $0x80
1:  jmp 1b
.section .note.GNU-stack,"",@progbits
