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
  2. ATA disk driver + persistent filesystem (survives reboot)
  3. Installer: boot live image -> partition/format disk -> copy system -> boots from disk, no USB needed
  4. Networking: PCI scan, NIC driver (e1000/RTL8139), Ethernet/ARP/IPv4/ICMP(ping), UDP/DHCP/DNS, TCP, HTTP in the browser
  5. M5 proper: physical memory manager, paging, ring 3, syscalls, fork/exec, ELF
Old note (M5): E820 physical page allocator, paging per process, TSS + ring 3, syscalls, fork/exec, ELF loader, run programs from /bin.
Note: commands are currently built into the kernel; there is no user mode yet.
Known: BIOS only (no UEFI), clock/battery are placeholders, serial log on COM1.
