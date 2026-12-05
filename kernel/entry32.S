/* 32-bit kernel entry. Bootloader jumps here in flat protected mode with ebx = boot info (phys 0x1000). */
.code32
.section .text.entry, "ax"
.global _start
_start:
    cli
    mov %ebx, %esi
    mov $__bss_start, %edi
    mov $__bss_end, %ecx
    sub %edi, %ecx
    xor %eax, %eax
    rep stosb
    mov $stack_top, %esp
    push %esi
    call kmain
1:  hlt
    jmp 1b

.section .bss
.align 16
stack_bottom: .skip 65536
stack_top:
.section .note.GNU-stack,"",@progbits
