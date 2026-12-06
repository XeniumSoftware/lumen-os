# Lumen OS - STATUS
Own BIOS bootloader (no Limine). C, x86, QEMU.
Build: `make 64` | `make 32` | `make both` (default `make`).  Run: `make run` (64-bit) / `make run32` (32-bit).
Outputs: 64bit.img, 32bit.img (objects in build64/, build32/).
Boot chain: boot/stage1.asm (MBR) -> boot/stage2.asm (A20, E820, VBE 1280x800x32 LFB, load kernel, then
  64-bit: PM -> long mode, identity map 4GiB + higher half 0xFFFFFFFF80000000 -> kernel/entry.S
  32-bit (-DARCH32): stay in flat PM, jump to 0x100000 -> kernel/entry32.S) -> kmain(bootinfo @ phys 0x1000).
Disk layout: LBA0 stage1, LBA1-8 stage2, LBA9+ flat kernel.bin (<=384KiB).
Done: M0-M4 (shell level): bootloader (32+64), graphics engine, Inter font, GDT/IDT/exceptions, PIC, PS/2 mouse (event queue) + cursor,
  window manager (kernel/wm.c): close/minimize/maximize, drag, raise, dock launch, Finder sidebar selection.
  PIT 100Hz, PS/2 keyboard, 32MB heap (kernel/heap.c), RAM VFS (kernel/vfs.c: /bin /dev /etc /home /tmp),
  interactive shell in Terminal (kernel/shell.c): ls cd pwd cat echo mkdir touch rm cp mv grep wc head clear uname mem uptime reboot, > >> |.
Xenium OS Browser (kernel/browser.c, dock icon X): xenium:// pages + local files from the VFS, HTML subset
  (h1 h2 p br ul/li hr a), address bar, back/forward/reload, arrow-key scrolling. No http(s): no network stack yet.
neofetch (shell.c): coloured info + drawn logo; terminal lines carry inline control codes (colour, info column, logo, swatches).
Roadmap, one feature at a time (finish + test each before starting the next):
  1. neofetch                        DONE
  2. ATA PIO disk driver (kernel/ata.c)  DONE
  3. Installer (kernel/installer.c, dock icon I)  DONE - copies bootloader+kernel from RAM to an ATA disk, verifies, boots alone
  3b. Persistent filesystem on the installed disk (files survive reboot)   DONE (kernel/pfs.c, opt-in: `fsformat YES`)
  4. Networking   DONE except TLS: kernel/pci.c, nic.c (e1000 + RTL8139), net.c (ARP, IPv4, ICMP, UDP, DHCP, DNS, TCP client, HTTP/1.0)
     Shell: ifconfig dhcp ping nslookup wget lspci cksum.  Browser loads http:// in the background.  No https (needs TLS).
  5. M5 proper: physical memory manager, paging, ring 3, syscalls, fork/exec, ELF
Old note (M5): E820 physical page allocator, paging per process, TSS + ring 3, syscalls, fork/exec, ELF loader, run programs from /bin.
Note: commands are currently built into the kernel; there is no user mode yet.
Known: BIOS only (no UEFI), clock/battery are placeholders, serial log on COM1.

Installer notes:
 - The kernel can't read USB, so the installer writes from RAM: stage1 @0x7C00, stage2 @0x7E00, staged kernel @0x10000
   (bootinfo carries ksect/klba/s2sect/boot_drive). Low RAM 0x10000-0x70000 MUST stay untouched (future PMM: reserve it).
 - Stage 2's changing variables sit in its last 64 bytes and stage 1's in byte 509, so the RAM copy can be restored to a pristine image.
   64-bit page tables moved to 0x70000 so they don't overwrite the staged kernel. GDT accessed bits are pre-set.
 - Target = ATA/IDE only (primary/secondary, master/slave). AHCI/NVMe/USB disks are not supported yet. Writes LBA 0..klba+ksect; the rest of the disk is untouched.
 - Shell: `lsblk` lists ATA disks.

Performance (the "freeze when clicking/moving" bug):
 - Cause: every hover/click/drag redrew and copied the whole 1280x800 screen, and each window shadow was ~22 full-size alpha layers.
 - Fix: clip rectangle in gfx (gfx_set_clip), damage rectangles in wm.c (only the changed area is redrawn and copied with rep movsl),
   gfx_shadow_opaque computes the shadow ring in one pass, fast paths in rect/rrect/text. Measured in QEMU: drag frame 250M -> 12M cycles.
 - kernel/mem.c: framebuffer mapped write-combining (PAT), NIC registers uncached (matters on real hardware, invisible in QEMU).
Persistence notes: two alternating snapshot slots from LBA 2048 (4 MiB each), header written last = commit, CRC32. Only the disk whose boot sector
 equals the running one is used. Commands: fsinfo, fsformat YES, sync. Autosave 1.5 s after the last change. /dev is never stored.
Network notes: polled (no IRQs), TCP is client-only, one segment in flight, in-order receive only. DNS uses the DHCP-provided server.
 Real PCs: Intel e1000-family and RTL8139 only (many PCs have RTL8168/I219: not supported yet).
M5 (ring 3, syscalls, fork/exec, ELF) is still open in this tree.

== M5 done (64-bit only) ==
 Ring 3 + TSS (GDT 0x18 user data, 0x20 user code, 0x28 TSS), int 0x80 syscalls (kernel/abi.h), physical page allocator from E820 (pmm.c),
 per-process page tables (vmm.c: user space = PML4 slot 1, kernel + identity map shared, supervisor-only), ELF64 loader (elf.c),
 round-robin scheduler (user mode preempted by the timer, kernel mode never), fork (deep copy), exec, wait, exit, kill, sbrk, tty stdin.
 User programs live in user/ (hello echo cat ls forktest crash spin ps free memtest sleep sh), are linked at 0x8000400000 (-mcmodel=large),
 embedded by tools/embed.py and copied to /bin by vfs_init. The terminal runs /bin programs directly (Ctrl+C stops one, Ctrl+D = EOF).
 Faults in user code (null, kernel address, #DE, #GP) only kill that process. Not done: pipes/dup2 for programs, COW fork, stack growth, SMEP/SMAP.
 The 32-bit kernel has no M5 (it still builds and boots).
== TLS (kernel/tls.c, crypto.c) ==
 TLS 1.2 client, ECDHE X25519, AES-128-GCM, SHA-256 PRF. wget/browser accept https://. Crypto verified against hashlib/cryptography/OpenSSL.
 NOT done: certificate validation (no trust store, no RSA/ECDSA verify, no hostname check) -> encrypted but open to man-in-the-middle.
 TLS 1.3-only servers fail (we offer 1.2 only). RNG = RDRAND (if present) + TSC hashed: weak on CPUs without RDRAND.
