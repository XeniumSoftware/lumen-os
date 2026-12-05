#include <stdint.h>
#include "boot.h"
#include "gfx.h"
#include "desktop.h"
#include "input.h"
#include "lib.h"
#include "shell.h"
#include "wm.h"

void kmain(struct bootinfo *bi) {
    serial_puts("lumen: kernel entered\n");
    if (bi->magic != BOOT_MAGIC) { serial_puts("lumen: bad boot info\n"); for (;;) asm volatile("hlt"); }
    heap_init();
    gfx_init(bi->fb_addr, bi->fb_pitch, (int)bi->fb_w, (int)bi->fb_h, bi->rpos, bi->gpos, bi->bpos);
    desktop_wallpaper();
    gfx_save_bg();
    shell_init();
    wm_init();
    wm_redraw();
    serial_puts("lumen: desktop drawn\n");
    idt_init();
    timer_init();
    mouse_init();
    asm volatile("sti");
    for (;;) {
        int x = 0, y = 0, b = 0, moved = 0;
        char k;
        while (mouse_pop(&x, &y, &b)) { wm_mouse(x, y, b); moved = 1; }
        while (kbd_pop(&k)) wm_key(k);
        wm_update();
        if (moved) gfx_cursor_move(x, y);
        asm volatile("cli");
        if (!mouse_pending() && !kbd_pending()) asm volatile("sti; hlt"); else asm volatile("sti");
    }
}
