#include <stdint.h>
#include "boot.h"
#include "gfx.h"
#include "desktop.h"
#include "input.h"
#include "lib.h"
#include "shell.h"
#include "wm.h"
#include "installer.h"
#include "pfs.h"
#include "mem.h"
#include "net.h"
#ifdef __x86_64__
#include "vmm.h"
#include "proc.h"
#include "pmm.h"
#endif

void kmain(struct bootinfo *bi) {
    serial_puts("lumen: kernel entered\n");
    if (bi->magic != BOOT_MAGIC) { serial_puts("lumen: bad boot info\n"); for (;;) asm volatile("hlt"); }
    heap_init();
    pmm_init(bi);
#ifdef __x86_64__
    vm_init();
#endif
    mem_writecombine(bi->fb_addr, (uint64_t)bi->fb_pitch * bi->fb_h);
    gfx_init(bi->fb_addr, bi->fb_pitch, (int)bi->fb_w, (int)bi->fb_h, bi->rpos, bi->gpos, bi->bpos);
    desktop_wallpaper();
    gfx_save_bg();
    installer_init(bi);
    shell_init();
    wm_init();
    wm_redraw();
    serial_puts("lumen: desktop drawn\n");
    idt_init();
#ifdef __x86_64__
    proc_init();
#endif
    timer_init();
    mouse_init();
    net_init();
    asm volatile("sti");
    for (;;) {
        int x = 0, y = 0, b = 0, moved = 0;
        char k;
        while (mouse_pop(&x, &y, &b)) { wm_mouse(x, y, b); moved = 1; }
        while (kbd_pop(&k)) wm_key(k);
        shell_poll();
        pfs_poll();
        net_poll();
        wm_update();
        if (moved) gfx_cursor_move(x, y);
#ifdef __x86_64__
        proc_tick();
        if (proc_has_ready()) { proc_yield(); continue; }   /* user programs run; the timer brings us back */
#endif
        asm volatile("cli");
        if (!mouse_pending() && !kbd_pending()) asm volatile("sti; hlt"); else asm volatile("sti");
    }
}
