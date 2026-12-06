; Lumen stage 2 - real mode -> protected mode -> long mode, then jumps to the kernel.
; Needs -DKSECT=<kernel sectors> -DKLBA=<kernel start LBA> -DS2SECT=<stage2 sectors>
bits 16
org 0x7E00

BOOTINFO equ 0x1000
MMAP     equ 0x1100
VBEINFO  equ 0x2000
MODEINFO equ 0x2200
KTMP_SEG equ 0x1000            ; kernel staged at physical 0x10000
KDEST    equ 0x100000          ; and copied to 1 MiB
KVIRT    equ 0xFFFFFFFF80100000

stage2:
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov [drive], dl
    mov al, '2'
    call putc16
    in al, 0x92                 ; fast A20
    or al, 2
    and al, 0xFE
    out 0x92, al
    mov di, BOOTINFO            ; clear boot info area
    mov cx, 0x400
    xor ax, ax
    rep stosw
    mov dword [BOOTINFO], 0x4E4D554C   ; 'LUMN'
    mov dword [BOOTINFO+32], KSECT     ; for the installer: kernel sectors,
    mov dword [BOOTINFO+36], KLBA      ; its start LBA,
    mov dword [BOOTINFO+40], S2SECT    ; stage 2 sectors,
    mov al, [drive]
    mov [BOOTINFO+44], al              ; and the BIOS boot drive
    call get_e820
    call set_vbe
    call load_kernel
    jmp enter_pm

putc16:
    mov ah, 0x0E
    mov bx, 7
    int 0x10
    ret

; ---- memory map (E820) ----
get_e820:
    xor ebx, ebx
    mov di, MMAP
    xor ebp, ebp
.next:
    mov eax, 0xE820
    mov edx, 0x534D4150
    mov ecx, 24
    mov dword [di+20], 1
    int 0x15
    jc .done
    cmp eax, 0x534D4150
    jne .done
    mov eax, [di+8]
    or eax, [di+12]
    jz .skip
    inc ebp
    add di, 24
.skip:
    test ebx, ebx
    jz .done
    cmp ebp, 64
    jb .next
.done:
    mov [BOOTINFO+28], ebp
    ret

; ---- VBE: find a 32bpp linear-framebuffer mode ----
set_vbe:
    mov di, VBEINFO
    mov dword [di], 0x32454256  ; 'VBE2'
    mov ax, 0x4F00
    int 0x10
    cmp ax, 0x004F
    jne vbe_fail
    mov ax, [VBEINFO+16]
    mov fs, ax
    mov bx, targets
.target:
    mov ax, [bx]
    test ax, ax
    jz vbe_fail
    mov [want_w], ax
    mov ax, [bx+2]
    mov [want_h], ax
    mov si, [VBEINFO+14]
.mode:
    mov cx, [fs:si]
    cmp cx, 0xFFFF
    je .nexttarget
    add si, 2
    mov [cur_mode], cx
    mov di, MODEINFO
    mov ax, 0x4F01
    int 0x10
    cmp ax, 0x004F
    jne .mode
    mov ax, [MODEINFO]
    and ax, 0x91                ; supported + graphics + LFB
    cmp ax, 0x91
    jne .mode
    mov ax, [MODEINFO+0x12]
    cmp ax, [want_w]
    jne .mode
    mov ax, [MODEINFO+0x14]
    cmp ax, [want_h]
    jne .mode
    cmp byte [MODEINFO+0x19], 32
    jne .mode
    push bx
    push si
    mov bx, [cur_mode]
    or bx, 0x4000
    mov ax, 0x4F02
    int 0x10
    pop si
    pop bx
    cmp ax, 0x004F
    jne .mode
    mov eax, [MODEINFO+0x28]
    mov [BOOTINFO+4], eax       ; fb address
    movzx eax, word [MODEINFO+0x10]
    mov [BOOTINFO+8], eax       ; pitch
    movzx eax, word [MODEINFO+0x12]
    mov [BOOTINFO+12], eax
    movzx eax, word [MODEINFO+0x14]
    mov [BOOTINFO+16], eax
    movzx eax, byte [MODEINFO+0x19]
    mov [BOOTINFO+20], eax
    mov al, [MODEINFO+0x20]
    mov [BOOTINFO+24], al       ; red position
    mov al, [MODEINFO+0x22]
    mov [BOOTINFO+25], al
    mov al, [MODEINFO+0x24]
    mov [BOOTINFO+26], al
    ret
.nexttarget:
    add bx, 4
    jmp .target
vbe_fail:
    mov al, 'V'
    call putc16
    cli
    hlt

; ---- load kernel to 0x10000 in 32 KiB chunks ----
load_kernel:
    mov eax, KSECT
    mov [remaining], eax
    mov dword [dap_lba], KLBA
    mov word [dap_seg], KTMP_SEG
.chunk:
    mov eax, [remaining]
    test eax, eax
    jz .ret
    cmp eax, 64
    jbe .n
    mov eax, 64
.n:
    mov [dap_cnt], ax
    mov si, dap
    mov dl, [drive]
    mov ah, 0x42
    int 0x13
    jc disk_fail
    movzx eax, word [dap_cnt]
    sub [remaining], eax
    add [dap_lba], eax
    add word [dap_seg], 0x800
    jmp .chunk
.ret:
    ret
disk_fail:
    mov al, 'D'
    call putc16
    cli
    hlt

enter_pm:
    cli
    lgdt [gdt_desc]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp dword 0x08:pm32

bits 32
pm32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov fs, ax
    mov gs, ax
    mov esp, 0x7000
    mov dx, 0x3F8
    mov al, 'P'
    out dx, al
    cld
    mov esi, 0x10000            ; copy kernel to 1 MiB
    mov edi, KDEST
    mov ecx, KSECT*128
    rep movsd
%ifdef ARCH32
    mov ebx, BOOTINFO           ; 32-bit kernel: stay in protected mode
    mov eax, KDEST
    jmp eax
%else
    mov edi, 0x70000            ; page tables (32 KiB) above the staged kernel, which must stay intact
    xor eax, eax
    mov ecx, 0x2000
    rep stosd
    mov dword [0x70000], 0x71003              ; PML4[0]   -> PDPT_low
    mov dword [0x70000+511*8], 0x76003        ; PML4[511] -> PDPT_high
    mov dword [0x71000], 0x72003              ; PDPT_low -> 4 page dirs
    mov dword [0x71008], 0x73003
    mov dword [0x71010], 0x74003
    mov dword [0x71018], 0x75003
    mov edi, 0x72000                          ; identity map 4 GiB (2 MiB pages)
    mov eax, 0x83
    mov ecx, 2048
.l1:
    mov [edi], eax
    add eax, 0x200000
    add edi, 8
    loop .l1
    mov dword [0x76000+510*8], 0x77003        ; PDPT_high[510] -> PD_high
    mov edi, 0x77000                          ; 0xFFFFFFFF80000000.. -> phys 0.. (128 MiB)
    mov eax, 0x83
    mov ecx, 64
.l2:
    mov [edi], eax
    add eax, 0x200000
    add edi, 8
    loop .l2
    mov eax, cr4
    or eax, 0x20                              ; PAE
    mov cr4, eax
    mov eax, 0x70000
    mov cr3, eax
    mov ecx, 0xC0000080                       ; EFER.LME
    rdmsr
    or eax, 0x100
    wrmsr
    mov eax, cr0
    or eax, 0x80000000                        ; paging on
    mov cr0, eax
    jmp 0x18:lm64

bits 64
lm64:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov dx, 0x3F8
    mov al, 'L'
    out dx, al
    mov edi, BOOTINFO
    mov rax, KVIRT
    jmp rax

%endif

align 8
gdt:
    dq 0
    dq 0x00CF9B000000FFFF       ; 0x08 code32 (accessed bit pre-set so RAM stays pristine)
    dq 0x00CF93000000FFFF       ; 0x10 data
    dq 0x00AF9B000000FFFF       ; 0x18 code64
gdt_end:
gdt_desc:
    dw gdt_end - gdt - 1
    dd gdt

targets:  dw 1280, 800, 1024, 768, 800, 600, 0, 0

; Everything stage 2 modifies lives in the last 64 bytes, so the installer can
; restore a pristine copy: zero these 64 bytes, then set the first byte to 0x10.
times S2SECT*512-64-($-$$) db 0
mut_block:
dap:      db 0x10, 0
dap_cnt:  dw 0
dap_off:  dw 0
dap_seg:  dw 0
dap_lba:  dq 0
drive:    db 0
cur_mode: dw 0
want_w:   dw 0
want_h:   dw 0
remaining: dd 0
times S2SECT*512-($-$$) db 0
