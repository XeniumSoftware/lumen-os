#include "wm.h"
#include "gfx.h"
#include "desktop.h"
#include "shell.h"
#include "browser.h"
#include "installer.h"
#include "vfs.h"
#include "icons_data.h"

static int wm_blit_icon(const char *name, int dx, int dy, int dsz) {
    int sw = 0, sh = 0;
    const uint32_t *src = icon_get(name, &sw, &sh);
    if (!src || sw <= 0 || sh <= 0) return 0;
    for (int y = 0; y < dsz; y++) {
        int sy = (y * sh) / dsz;
        for (int x = 0; x < dsz; x++) {
            int sx = (x * sw) / dsz;
            uint32_t px = src[sy * sw + sx];
            uint8_t a = (uint8_t)(px >> 24);
            if (a > 0) gfx_put(dx + x, dy + y, px & 0xFFFFFF, a);
        }
    }
    return 1;
}

#ifdef __x86_64__
#define ARCHSTR "64-bit (x86_64)"
#define ARCHUN  "x86_64"
#else
#define ARCHSTR "32-bit (i686)"
#define ARCHUN  "i686"
#endif

#define NAPP 8          /* 7 dock apps + Welcome */
#define APP_INSTALL 6
#define APP_WELCOME 7
#define TB 30
#define SIDE 150
#define MENUH 27

enum { CLOSED, OPEN, MINIMIZED };
struct win { int x, y, w, h, rx, ry, rw, rh, state, max, sel; };
static struct win wins[NAPP];
static int order[NAPP];                 /* bottom .. top */
static struct win disp_wins[2][NAPP];
static int disp_order[2][NAPP];
static int cur_disp = 0;
static struct desktop_qs qs = { 0, 1, 1, 0, 0, 0, 0, 80, 65, 87, TB_WINDOWS, 0, 0 };
static int qs_drag = 0;
static int win_anim[NAPP];
static int start_anim = 0, qs_anim = 0;
static const char *names[NAPP] = { "Finder", "Terminal", "Xenium OS Browser", "Notes", "Music", "Settings", "Install Lumen", "Welcome" };
static int drag = -1, dox, doy, hover_w = -1, hover_b = -1, prevleft, prevright;
static int start_open = 0, ctx_open = 0, ctx_x = 0, ctx_y = 0;
static int explorer_sel = -1;
static struct vnode *explorer_cwd = 0;

static struct vnode *explorer_dir(int sel) {
    if (sel == 0) {
        struct vnode *h = vfs_lookup(vfs_root(), "home");
        if (h && h->type == VD) return h;
    }
    return vfs_root();
}

static struct vnode *explorer_nth(struct vnode *dir, int idx) {
    int i = 0;
    for (struct vnode *c = dir ? dir->child : 0; c; c = c->next) {
        if (i == idx) return c;
        i++;
    }
    return 0;
}

static void create_unique_vnode(struct vnode *dir, const char *pfx, const char *ext, int type) {
    char name[32];
    for (int n = 1; n < 100; n++) {
        int k = 0;
        while (pfx[k] && k < 20) { name[k] = pfx[k]; k++; }
        if (n >= 10) name[k++] = '0' + n / 10;
        name[k++] = '0' + n % 10;
        for (int j = 0; ext[j] && k < 30; j++) name[k++] = ext[j];
        name[k] = 0;
        if (!vfs_lookup(dir, name)) {
            vfs_create(dir, name, type);
            return;
        }
    }
}

/* ---- damage tracking: only the rectangle that changed is redrawn and copied to the screen ---- */
static int dx0 = 1, dy0 = 1, dx1 = 0, dy1 = 0;            /* empty when dx0 >= dx1 */
#define SHMARGIN 40                                         /* how far a window's shadow reaches */
static void dmg(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (dx0 >= dx1) { dx0 = x; dy0 = y; dx1 = x + w; dy1 = y + h; return; }
    if (x < dx0) dx0 = x;
    if (y < dy0) dy0 = y;
    if (x + w > dx1) dx1 = x + w;
    if (y + h > dy1) dy1 = y + h;
}
static void dmg_win(const struct win *w) { dmg(w->x - SHMARGIN, w->y - SHMARGIN, w->w + 2 * SHMARGIN, w->h + 2 * SHMARGIN + 10); }
static unsigned running_mask(void);
static void dmg_chrome(void) {                              /* menu bar (app name) and dock (running dots) */
    int bx, by, bw, bh;
    dmg(0, 0, gfx_w(), MENUH + 1);
    desktop_dock_rect(qs.tb_style, running_mask(), &bx, &by, &bw, &bh);
    dmg(0, by - 20, gfx_w(), bh + 30);
}
static void dmg_all(void) { dmg(0, 0, gfx_w(), gfx_h()); }
static void dmg_start(void) {
    int sx, sy, sw, sh;
    desktop_start_rect(&sx, &sy, &sw, &sh);
    dmg(sx - 20, sy - 20, sw + 40, sh + 40);
}
static void dmg_qs(void) {
    int qx, qy, qw, qh;
    desktop_qs_rect(&qx, &qy, &qw, &qh);
    dmg(qx - 20, qy - 20, qw + 40, qh + 40);
}
static void switch_display(int d) {
    if (d == cur_disp || d < 0 || d > 1) return;
    for (int i = 0; i < NAPP; i++) {
        disp_wins[cur_disp][i] = wins[i];
        disp_order[cur_disp][i] = order[i];
    }
    cur_disp = d;
    for (int i = 0; i < NAPP; i++) {
        wins[i] = disp_wins[cur_disp][i];
        order[i] = disp_order[cur_disp][i];
    }
    drag = -1;
    dmg_all();
}
static void dmg_ctx(void) {
    int cx, cy, cw, ch;
    desktop_ctx_rect(ctx_x, ctx_y, &cx, &cy, &cw, &ch);
    dmg(cx - 16, cy - 16, cw + 32, ch + 32);
}
static unsigned running_mask(void) {
    unsigned run = 0;
    for (int i = 0; i < DOCK_N; i++) if (wins[i].state != CLOSED) run |= 1u << i;
    return run;
}

static void raise_win(int a) {
    int k = 0;
    for (int i = 0; i < NAPP; i++) if (order[i] != a) order[k++] = order[i];
    order[NAPP - 1] = a;
}
static int top_app(void) {
    for (int k = NAPP - 1; k >= 0; k--) if (wins[order[k]].state == OPEN) return order[k];
    return -1;
}
static void setwin(int a, int x, int y, int w, int h, int st) {
    wins[a] = (struct win){ x, y, w, h, x, y, w, h, st, 0, 1 };
}

void wm_init(void) {
    int W = gfx_w();
    for (int i = 0; i < NAPP; i++) order[i] = i;
    setwin(0, 120, 90, 640, 400, CLOSED);
    setwin(1, 200, 120, 640, 380, CLOSED);
    setwin(2, 150, 80, 720, 520, CLOSED);
    setwin(3, 240, 130, 420, 320, CLOSED);
    setwin(4, 280, 120, 440, 300, CLOSED);
    setwin(5, 220, 100, 520, 360, CLOSED);
    setwin(APP_INSTALL, 330, 90, 620, 440, CLOSED);
    setwin(APP_WELCOME, W / 2 - 300, 110, 600, 360, CLOSED);
    for (int i = 0; i < NAPP; i++) {
        disp_wins[0][i] = wins[i]; disp_wins[1][i] = wins[i];
        disp_order[0][i] = order[i]; disp_order[1][i] = order[i];
    }
    browser_init();
    dmg_all();
}

/* ---- hit testing ---- */
static int hit_win(int x, int y) {
    for (int k = NAPP - 1; k >= 0; k--) {
        struct win *w = &wins[order[k]];
        if (w->state == OPEN && x >= w->x && y >= w->y && x < w->x + w->w && y < w->y + w->h) return order[k];
    }
    return -1;
}
static int btn_at(struct win *w, int x, int y) {
    for (int i = 0; i < 3; i++) {
        int dx = x - (w->x + 20 + 20 * i), dy = y - (w->y + 15);
        if (dx * dx + dy * dy <= 64) return i;
    }
    return -1;
}
static int side_at(struct win *w, int x, int y) {
    if (x < w->x + 8 || x >= w->x + SIDE - 8) return -1;
    for (int i = 0; i < 5; i++) {
        int ey = w->y + 64 + i * 26;
        if (y >= ey - 4 && y < ey + 20) return i;
    }
    return -1;
}
static void toggle_max(struct win *w) {
    if (!w->max) {
        w->rx = w->x; w->ry = w->y; w->rw = w->w; w->rh = w->h;
        w->x = 0; w->y = MENUH; w->w = gfx_w(); w->h = gfx_h() - MENUH; w->max = 1;
    } else {
        w->x = w->rx; w->y = w->ry; w->w = w->rw; w->h = w->rh; w->max = 0;
    }
}

void wm_mouse(int x, int y, int b) {
    int left = b & 1, press = left && !prevleft;
    int right = (b & 2) != 0, rpress = right && !prevright;
    prevleft = left;
    prevright = right;
    if (rpress) {
        if (start_open) { start_open = 0; dmg_start(); dmg_chrome(); }
        if (qs.open) { qs.open = 0; dmg_qs(); }
        if (ctx_open) dmg_ctx();
        ctx_open = 1; ctx_x = x; ctx_y = y;
        dmg_ctx();
        return;
    }
    if (qs_drag) {
        if (left) {
            if (desktop_qs_drag(x, y, &qs, qs_drag)) dmg_qs();
            return;
        }
        qs_drag = 0;
    }
    if (drag >= 0) {
        if (left) {
            struct win *w = &wins[drag];
            int nx = x - dox, ny = y - doy;
            if (ny < MENUH) ny = MENUH;
            if (ny > gfx_h() - 40) ny = gfx_h() - 40;
            if (nx < 80 - w->w) nx = 80 - w->w;
            if (nx > gfx_w() - 80) nx = gfx_w() - 80;
            if (nx != w->x || ny != w->y) { dmg_win(w); w->x = nx; w->y = ny; dmg_win(w); }
            return;
        }
        dmg_win(&wins[drag]); drag = -1;      /* released: redraw with full shadows */
    }
    int hw = hit_win(x, y), hb = hw >= 0 ? btn_at(&wins[hw], x, y) : -1;
    int hov = hb >= 0 ? hw : -1;
    if (hov != hover_w || hb != hover_b) {
        if (hover_w >= 0) dmg(wins[hover_w].x, wins[hover_w].y, wins[hover_w].w, TB);
        if (hov >= 0) dmg(wins[hov].x, wins[hov].y, wins[hov].w, TB);
        hover_w = hov; hover_b = hb;
    }
    if (!press) return;

    if (ctx_open) {
        int ci = desktop_ctx_hit(x, y, ctx_x, ctx_y);
        ctx_open = 0; dmg_ctx();
        if (ci == 0)      { create_unique_vnode(vfs_root(), "NewFile", ".txt", VF); wins[0].state = OPEN; raise_win(0); dmg_win(&wins[0]); dmg_chrome(); }
        else if (ci == 1) { create_unique_vnode(vfs_root(), "NewFolder", "", VD);   wins[0].state = OPEN; raise_win(0); dmg_win(&wins[0]); dmg_chrome(); }
        else if (ci == 2) { wins[1].state = OPEN; raise_win(1); dmg_win(&wins[1]); dmg_chrome(); }
        else if (ci == 3) { wins[2].state = OPEN; raise_win(2); dmg_win(&wins[2]); dmg_chrome(); }
        else if (ci == 4) { wins[5].state = OPEN; raise_win(5); dmg_win(&wins[5]); dmg_chrome(); }
        else if (ci == 5) { dmg_all(); }
        if (ci != -1) return;
    }

    if (start_open) {
        int si = desktop_start_hit(x, y);
        if (si >= 0) {
            wins[si].state = OPEN; raise_win(si); dmg_win(&wins[si]);
            start_open = 0; dmg_start(); dmg_chrome();
            return;
        }
        if (si == -2) return;
        start_open = 0; dmg_start(); dmg_chrome();
    }

    if (qs.open) {
        int qh = desktop_qs_hit(x, y, &qs);
        if (qh) {
            if (qh == 2 || qh == 3) qs_drag = qh;
            dmg_qs();
            dmg_chrome();
            return;
        }
        qs.open = 0; qs.wifi_page = 0; dmg_qs();
    }

    unsigned run = running_mask();
    int di = desktop_dock_hit(x, y, run, qs.tb_style);
    if (di == -3) {
        start_open = !start_open;
        if (start_open) start_anim = 4;
        dmg_start(); dmg_chrome();
    } else if (di == -4) {
        switch_display(0);
    } else if (di == -5) {
        switch_display(1);
    } else if (di == -6) {
        qs.open = !qs.open;
        if (qs.open) qs_anim = 4;
        else qs.wifi_page = 0;
        dmg_qs();
    } else if (di >= 0) {
        if (wins[di].state == OPEN && di == top_app()) {
            wins[di].state = MINIMIZED;
        } else {
            if (wins[di].state != OPEN) win_anim[di] = 4;
            wins[di].state = OPEN; raise_win(di);
        }
        dmg_win(&wins[di]); dmg_chrome();
    } else if (di == -1 && hw >= 0) {
        struct win *w = &wins[hw];
        raise_win(hw); dmg_win(w); dmg_chrome();
        if (hb == 0) w->state = CLOSED;
        else if (hb == 1) w->state = MINIMIZED;
        else if (hb == 2) { toggle_max(w); dmg_win(w); }
        else if (y < w->y + TB) { if (!w->max) { drag = hw; dox = x - w->x; doy = y - w->y; } }
        else if (hw == 2) { browser_click(x, y, w->x, w->y, w->w); dmg(w->x, w->y, w->w, w->h); }
        else if (hw == APP_INSTALL) { installer_click(x, y); dmg(w->x, w->y, w->w, w->h); }
        else if (hw == 5) {
            int bx = w->x + 28, by = w->y + 104;
            if (x >= bx && x < bx + 220 && y >= by && y < by + 32) {
                qs.tb_style = (qs.tb_style == TB_WINDOWS) ? TB_MACOS : TB_WINDOWS;
                dmg_all();
            } else if (x >= bx && x < bx + 220 && y >= w->y + 174 && y < w->y + 206) {
                qs.hotspot = !qs.hotspot;
                dmg(w->x, w->y, w->w, w->h);
            } else if (y >= w->y + 246 && y < w->y + 280) {
                for (int i = 0; i < 4; i++) {
                    int wx = bx + i * 110;
                    if (x >= wx && x < wx + 100) {
                        desktop_set_wallpaper(i);
                        desktop_wallpaper();
                        gfx_save_bg();
                        dmg_all();
                        break;
                    }
                }
            }
        }
        else if (hw == 0) {
            int s = side_at(w, x, y);
            struct vnode *dir = explorer_cwd ? explorer_cwd : explorer_dir(w->sel);
            if (s >= 0 && s < 5) { w->sel = s; explorer_cwd = 0; explorer_sel = -1; dmg(w->x, w->y, w->w, w->h); }
            else if (x >= w->x + SIDE && y >= w->y + TB && y < w->y + TB + 30) {
                if (x < w->x + SIDE + 76 && explorer_cwd && explorer_cwd->parent) {
                    explorer_cwd = explorer_cwd->parent;
                    explorer_sel = -1;
                    dmg(w->x, w->y, w->w, w->h);
                }
            }
            else if (x >= w->x + SIDE && y >= w->y + TB + 30 && y < w->y + TB + 64) {
                int bx = w->x + SIDE + 12;
                if (x >= bx && x < bx + 84) { create_unique_vnode(dir, "NewFile", ".txt", VF); dmg(w->x, w->y, w->w, w->h); }
                else if (x >= bx + 90 && x < bx + 184) { create_unique_vnode(dir, "NewFolder", "", VD); dmg(w->x, w->y, w->w, w->h); }
                else if (x >= bx + 190 && x < bx + 258) {
                    struct vnode *t = explorer_nth(dir, explorer_sel);
                    if (t) { vfs_unlink(t); explorer_sel = -1; dmg(w->x, w->y, w->w, w->h); }
                }
            } else if (x >= w->x + SIDE && y >= w->y + TB + 88) {
                int idx = (y - (w->y + TB + 88)) / 24;
                if (idx == explorer_sel) {
                    struct vnode *t = explorer_nth(dir, idx);
                    if (t && t->type == VD) { explorer_cwd = t; explorer_sel = -1; }
                } else {
                    explorer_sel = idx;
                }
                dmg(w->x, w->y, w->w, w->h);
            }
        }
        else if (hw == APP_WELCOME) { int s = side_at(w, x, y); if (s >= 0) { w->sel = s; dmg(w->x, w->y, w->w, w->h); } }
    }
}

/* ---- drawing ---- */
static void app_body(int a, struct win *w) {
    int x = w->x, y = w->y, ww = w->w, h = w->h;
    int cx = x + 28, cy = y + 54;
    if (a == 0 || a == APP_WELCOME) {
        static const char *fav_exp[] = { "Home", "Desktop", "Documents", "Downloads", "This PC (/)" };
        static const char *fav_wel[] = { "AirDrop", "Desktop", "Documents", "Downloads", "Applications" };
        gfx_rrect_ex(x, y + TB, SIDE, h - TB, w->max ? 0 : 10, RGB(236, 238, 244), RGB(228, 232, 240), 255, 4);
        gfx_rect(x + SIDE, y + TB, 1, h - TB, 0x000000, 20);
        gfx_text(FONT_SMALL, x + 14, y + 44, a == 0 ? "Explorer" : "Favourites", RGB(130, 134, 146), 255);
        for (int i = 0; i < 5; i++) {
            int ey = y + 64 + i * 26, on = (i == w->sel);
            if (on) gfx_rrect(x + 8, ey - 4, SIDE - 16, 24, 6, RGB(10, 110, 255), 255);
            gfx_circle(x + 22, ey + 8, 5, on ? 0xFFFFFF : RGB(10, 110, 255), 255);
            gfx_text(FONT_REGULAR, x + 36, ey, a == 0 ? fav_exp[i] : fav_wel[i], on ? 0xFFFFFF : RGB(40, 40, 46), 255);
        }
        cx = x + SIDE + 28;
    }
    if (a == APP_WELCOME) {
        gfx_text(FONT_TITLE, cx, y + 54, "Welcome to Lumen OS", RGB(28, 28, 32), 255);
        gfx_text(FONT_REGULAR, cx, y + 94, "A macOS-inspired operating system, written from scratch in C.", RGB(90, 94, 106), 255);
        static const char *ms[] = { "M0  Own bootloader (BIOS to 32/64-bit)", "M1  Graphics engine + Inter font", "M2  Interrupts, mouse, keyboard, windows", "M3  Heap + RAM filesystem (VFS)", "M4  Shell, pipes, redirection", "M5  Ring 3, syscalls, fork/exec, ELF" };
        for (int i = 0; i < 6; i++) {
            int ey = y + 128 + i * 28;
            gfx_rrect(cx, ey - 2, 20, 20, 6, RGB(40, 200, 64), 255);
            gfx_text(FONT_REGULAR, cx + 32, ey, ms[i], RGB(28, 28, 32), 255);
        }
        gfx_text(FONT_SMALL, cx, y + h - 22, "Build: " ARCHSTR, RGB(130, 134, 146), 255);
    } else if (a == 0) {
        int tx = x + SIDE, ty = y + TB, tw = ww - SIDE;
        /* Top navigation bar: Back, Forward, Up, Refresh, Breadcrumb, Search */
        gfx_rect(tx, ty, tw, 30, RGB(248, 249, 252), 255);
        gfx_rect(tx, ty + 30, tw, 1, 0x000000, 15);
        gfx_text(FONT_SMALL, tx + 10, ty + 7, "<  >  ^  R", RGB(90, 94, 106), 255);
        gfx_rrect(tx + 82, ty + 4, tw - 210, 22, 5, RGB(236, 238, 244), 255);
        struct vnode *dir = explorer_cwd ? explorer_cwd : explorer_dir(w->sel);
        gfx_text(FONT_SMALL, tx + 92, ty + 7, dir->name[0] ? dir->name : "This PC > Root (/)", RGB(50, 54, 64), 255);
        gfx_rrect(tx + tw - 120, ty + 4, 110, 22, 5, RGB(236, 238, 244), 255);
        gfx_text(FONT_SMALL, tx + tw - 110, ty + 7, "Search...", RGB(140, 144, 156), 255);

        /* Command bar: + New File, + New Folder, Delete, Sort, View */
        gfx_rect(tx, ty + 30, tw, 34, RGB(242, 244, 248), 255);
        gfx_rect(tx, ty + 64, tw, 1, 0x000000, 20);
        int bx = tx + 12, by = ty + 35;
        gfx_rrect(bx, by, 84, 24, 5, RGB(10, 110, 255), 255);
        gfx_text(FONT_SMALL, bx + 10, by + 4, "+ New File", 0xFFFFFF, 255);
        gfx_rrect(bx + 90, by, 94, 24, 5, RGB(224, 228, 236), 255);
        gfx_text(FONT_SMALL, bx + 98, by + 4, "+ New Folder", RGB(40, 40, 46), 255);
        gfx_rrect(bx + 190, by, 68, 24, 5, RGB(240, 215, 215), 255);
        gfx_text(FONT_SMALL, bx + 204, by + 4, "Delete", RGB(170, 40, 40), 255);
        gfx_text(FONT_SMALL, bx + 274, by + 4, "Sort   View", RGB(90, 94, 106), 255);

        /* Details table header */
        gfx_text(FONT_SMALL, tx + 16, ty + 68, "Name", RGB(110, 114, 126), 255);
        gfx_text(FONT_SMALL, tx + tw - 210, ty + 68, "Date modified", RGB(110, 114, 126), 255);
        gfx_text(FONT_SMALL, tx + tw - 116, ty + 68, "Type", RGB(110, 114, 126), 255);
        gfx_text(FONT_SMALL, tx + tw - 52, ty + 68, "Size", RGB(110, 114, 126), 255);
        gfx_rect(tx + 8, ty + 85, tw - 16, 1, 0x000000, 15);

        /* VFS file/folder rows */
        int ly = ty + 88, idx = 0;
        for (struct vnode *c = dir ? dir->child : 0; c; c = c->next, idx++) {
            if (ly + 24 > y + h - 8) break;
            int on = (idx == explorer_sel);
            if (on) gfx_rrect(tx + 8, ly, tw - 16, 22, 5, RGB(220, 234, 255), 255);
            uint32_t badge = (c->type == VD) ? RGB(255, 195, 60) : RGB(80, 160, 245);
            if (!wm_blit_icon(c->type == VD ? "folder" : "file", tx + 16, ly + 3, 16))
                gfx_rrect(tx + 16, ly + 3, 16, 16, 4, badge, 255);
            gfx_text(FONT_REGULAR, tx + 40, ly + 2, c->name, RGB(35, 35, 42), 255);
            gfx_text(FONT_SMALL, tx + tw - 210, ly + 4, "Today", RGB(130, 134, 146), 255);
            gfx_text(FONT_SMALL, tx + tw - 116, ly + 4, c->type == VD ? "Folder" : "File", RGB(130, 134, 146), 255);
            gfx_text(FONT_SMALL, tx + tw - 52, ly + 4, c->type == VD ? "--" : "1 KB", RGB(130, 134, 146), 255);
            ly += 24;
        }
    } else if (a == 1) {
        term_draw(x, y, ww, h, w->max);
    } else if (a == 2) {
        browser_draw(x, y, ww, h, w->max);
    } else if (a == APP_INSTALL) {
        installer_draw(x, y, ww, h);
    } else if (a == 5) {
        static const char *wp_names[4] = { "Nebula", "Ocean", "Aurora", "Midnight" };
        int cur_wp = desktop_get_wallpaper();
        gfx_text(FONT_TITLE, cx, y + 54, "Settings", RGB(28, 28, 32), 255);
        gfx_text(FONT_REGULAR, cx, y + 84, "Taskbar Style:", RGB(90, 94, 106), 255);
        gfx_rrect(cx, y + 104, 220, 32, 8, RGB(10, 110, 255), 255);
        gfx_text(FONT_BOLD, cx + 16, y + 112,
                 qs.tb_style == TB_WINDOWS ? "Windows Taskbar" : "macOS Dock", 0xFFFFFF, 255);

        gfx_text(FONT_REGULAR, cx, y + 154, "Mobile Hotspot (SSID: Lumen-AP):", RGB(90, 94, 106), 255);
        gfx_rrect(cx, y + 174, 220, 32, 8, qs.hotspot ? RGB(40, 180, 90) : RGB(150, 154, 166), 255);
        gfx_text(FONT_BOLD, cx + 16, y + 182, qs.hotspot ? "Hotspot: ON" : "Hotspot: OFF", 0xFFFFFF, 255);

        gfx_text(FONT_REGULAR, cx, y + 224, "Wallpaper:", RGB(90, 94, 106), 255);
        for (int i = 0; i < 4; i++) {
            int wx = cx + i * 110;
            gfx_rrect(wx, y + 246, 100, 34, 8, (cur_wp == i) ? RGB(10, 110, 255) : RGB(224, 228, 236), 255);
            gfx_text(FONT_SMALL, wx + 16, y + 255, wp_names[i], (cur_wp == i) ? 0xFFFFFF : RGB(40, 40, 46), 255);
        }
    } else {
        static const uint32_t top[] = { 0, 0, RGB(120, 220, 255), RGB(255, 228, 110), RGB(120, 235, 140), RGB(190, 190, 200) };
        static const uint32_t bot[] = { 0, 0, RGB(30, 120, 255), RGB(255, 184, 30), RGB(30, 170, 70), RGB(110, 110, 125) };
        int mx = x + ww / 2, my = y + h / 2;
        gfx_rrect_vgrad(mx - 36, my - 52, 72, 72, 18, top[a], bot[a], 255);
        int tw = gfx_text_w(FONT_TITLE, names[a]);
        gfx_text(FONT_TITLE, mx - tw / 2, my + 34, names[a], RGB(28, 28, 32), 255);
        const char *m = "Coming in a later milestone";
        gfx_text(FONT_REGULAR, mx - gfx_text_w(FONT_REGULAR, m) / 2, my + 70, m, RGB(130, 134, 146), 255);
    }
}

static void draw_win(int a, int active) {
    struct win *w = &wins[a];
    int orig_y = w->y;
    if (win_anim[a] > 0) w->y += win_anim[a] * 8;
    int r = w->max ? 0 : 10;
    if (!w->max) {
        if (drag == a) gfx_shadow_opaque(w->x, w->y, w->w, w->h, r, 8, 5, 6);
        else if (active) gfx_shadow_opaque(w->x, w->y, w->w, w->h, r, 22, 12, 5);
        else gfx_shadow_opaque(w->x, w->y, w->w, w->h, r, 12, 6, 4);
    }
    gfx_rrect(w->x, w->y, w->w, w->h, r, RGB(250, 250, 252), 255);
    app_body(a, w);
    gfx_rrect_ex(w->x, w->y, w->w, TB, r, RGB(238, 238, 240), RGB(222, 222, 226), 255, 3);
    gfx_rect(w->x, w->y + TB, w->w, 1, 0x000000, 35);
    static const uint32_t ring[] = { RGB(224, 68, 60), RGB(222, 160, 30), RGB(30, 170, 50) };
    static const uint32_t fill[] = { RGB(255, 95, 87), RGB(254, 188, 46), RGB(40, 200, 64) };
    static const char *glyph[] = { "x", "-", "+" };
    for (int i = 0; i < 3; i++) {
        int bx = w->x + 20 + 20 * i, by = w->y + 15;
        gfx_circle(bx, by, 7, active ? ring[i] : RGB(190, 190, 195), 255);
        gfx_circle(bx, by, 6, active ? fill[i] : RGB(208, 208, 212), 255);
        if (hover_w == a && hover_b >= 0) gfx_text(FONT_SMALL, bx - gfx_text_w(FONT_SMALL, glyph[i]) / 2, by - 8, glyph[i], RGB(70, 40, 30), 200);
    }
    int tw = gfx_text_w(FONT_BOLD, names[a]);
    gfx_text(FONT_BOLD, w->x + (w->w - tw) / 2, w->y + 6, names[a], active ? RGB(60, 60, 66) : RGB(150, 150, 156), 255);
    w->y = orig_y;
}

static void redraw_rect(int x0, int y0, int x1, int y1) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > gfx_w()) x1 = gfx_w();
    if (y1 > gfx_h()) y1 = gfx_h();
    int w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0) return;
    gfx_set_clip(x0, y0, w, h);
    gfx_restore_bg(x0, y0, w, h);
    int top = top_app();
    if (y0 < MENUH + 1) desktop_menubar(top >= 0 ? names[top] : "Finder");
    for (int k = 0; k < NAPP; k++) {
        struct win *wn = &wins[order[k]];
        if (wn->state == OPEN && gfx_clip_hit(wn->x - SHMARGIN, wn->y - SHMARGIN, wn->w + 2 * SHMARGIN, wn->h + 2 * SHMARGIN + 10))
            draw_win(order[k], order[k] == top);
    }
    int bx, by, bw, bh;
    unsigned run = running_mask();
    desktop_dock_rect(qs.tb_style, run, &bx, &by, &bw, &bh);
    if (gfx_clip_hit(0, by - 20, gfx_w(), bh + 30)) {
        desktop_dock(run, start_open, cur_disp, qs.tb_style, qs.bat_pct);
    }
    if (start_open) {
        int sx, sy, sw, sh;
        desktop_start_rect(&sx, &sy, &sw, &sh);
        if (gfx_clip_hit(sx - 20, sy - 20, sw + 40, sh + 40)) desktop_start_menu();
    }
    if (qs.open) {
        int qx, qy, qw, qh;
        desktop_qs_rect(&qx, &qy, &qw, &qh);
        if (gfx_clip_hit(qx - 20, qy - 20, qw + 40, qh + 40)) desktop_qs_menu(&qs);
    }
    if (ctx_open) {
        int cx, cy, cw, ch;
        desktop_ctx_rect(ctx_x, ctx_y, &cx, &cy, &cw, &ch);
        if (gfx_clip_hit(cx - 16, cy - 16, cw + 32, ch + 32)) desktop_ctx_menu(ctx_x, ctx_y);
    }
    gfx_present_rect(x0, y0, w, h);
    gfx_reset_clip();
}
void wm_redraw(void) { dx0 = 1; dx1 = 0; redraw_rect(0, 0, gfx_w(), gfx_h()); }
void wm_key(char c) {
    if ((unsigned char)c == 0x80) {
        if (ctx_open) { ctx_open = 0; dmg_ctx(); }
        start_open = !start_open;
        dmg_start();
        dmg_chrome();
        return;
    }
    int t = top_app();
    if (t == 1) term_key(c);
    else if (t == 2) browser_key(c);
    else if (t == APP_INSTALL) { }
    else return;
    dmg(wins[t].x, wins[t].y, wins[t].w, wins[t].h);
}
void wm_invalidate(void) { dmg(wins[1].x, wins[1].y, wins[1].w, wins[1].h); }   /* terminal content changed (async output) */
void wm_invalidate_app(int a) { if (wins[a].state == OPEN) dmg(wins[a].x, wins[a].y, wins[a].w, wins[a].h); }
void wm_update(void) {
    if (dx0 >= dx1) return;
    int a = dx0, b = dy0, c = dx1, d = dy1;
    dx0 = 1; dx1 = 0;
    redraw_rect(a, b, c, d);
    /* Step open animations */
    for (int i = 0; i < NAPP; i++) {
        if (win_anim[i] > 0) { win_anim[i]--; dmg_win(&wins[i]); }
    }
    if (start_anim > 0) { start_anim--; dmg_start(); }
    if (qs_anim > 0) { qs_anim--; dmg_qs(); }
}
