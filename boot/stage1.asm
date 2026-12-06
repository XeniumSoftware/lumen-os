; Lumen stage 1 - 512-byte MBR. Loads stage 2 (LBA 1..S2SECT) to 0000:7E00 and jumps to it.
bits 16
org 0x7C00
start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti
    mov [drive], dl
    mov si, dap
    mov ah, 0x42
    int 0x13
    jc fail
    mov dl, [drive]
    jmp 0x0000:0x7E00
fail:
    mov ax, 0x0E44          ; 'D' = disk error
    xor bx, bx
    int 0x10
    cli
    hlt
dap:    db 0x10, 0
        dw S2SECT
        dw 0x7E00, 0
        dq 1
times 509-($-$$) db 0
drive:  db 0            ; offset 509: only byte stage1 modifies at run time (installer zeroes it)
dw 0xAA55
