#include "wm.h"
#include "gfx.h"
#include "desktop.h"
#include "shell.h"
#include "browser.h"
#include "installer.h"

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
static const char *names[NAPP] = { "Finder", "Terminal", "Xenium OS Browser", "Notes", "Music", "Settings", "Install Lumen", "Welcome" };
static int drag = -1, dox, doy, hover_w = -1, hover_b = -1, prevleft;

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
static void dmg_chrome(void) {                              /* menu bar (app name) and dock (running dots) */
    int bx, by, bw, bh;
    dmg(0, 0, gfx_w(), MENUH + 1);
    desktop_dock_rect(&bx, &by, &bw, &bh);
    dmg(bx - 20, by - 20, bw + 40, bh + 30);
}
static void dmg_all(void) { dmg(0, 0, gfx_w(), gfx_h()); }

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
    setwin(APP_WELCOME, W / 2 - 300, 110, 600, 360, OPEN);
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
    prevleft = left;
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

    int di = desktop_dock_hit(x, y);
    if (di >= 0) {
        wins[di].state = OPEN; raise_win(di); dmg_win(&wins[di]); dmg_chrome();
    } else if (di == -1 && hw >= 0) {
        struct win *w = &wins[hw];
        raise_win(hw); dmg_win(w); dmg_chrome();
        if (hb == 0) w->state = CLOSED;
        else if (hb == 1) w->state = MINIMIZED;
        else if (hb == 2) { toggle_max(w); dmg_win(w); }
        else if (y < w->y + TB) { if (!w->max) { drag = hw; dox = x - w->x; doy = y - w->y; } }
        else if (hw == 2) { browser_click(x, y, w->x, w->y, w->w); dmg(w->x, w->y, w->w, w->h); }
        else if (hw == APP_INSTALL) { installer_click(x, y); dmg(w->x, w->y, w->w, w->h); }
        else if (hw == 0 || hw == APP_WELCOME) { int s = side_at(w, x, y); if (s >= 0) { w->sel = s; dmg(w->x, w->y, w->w, w->h); } }
    }
}

/* ---- drawing ---- */
static void app_body(int a, struct win *w) {
    int x = w->x, y = w->y, ww = w->w, h = w->h;
    int cx = x + 28, cy = y + 54;
    if (a == 0 || a == APP_WELCOME) {
        static const char *fav[] = { "AirDrop", "Desktop", "Documents", "Downloads", "Applications" };
        gfx_rrect_ex(x, y + TB, SIDE, h - TB, w->max ? 0 : 10, RGB(232, 235, 242), RGB(224, 228, 238), 255, 4);
        gfx_rect(x + SIDE, y + TB, 1, h - TB, 0x000000, 20);
        gfx_text(FONT_SMALL, x + 14, y + 44, "Favourites", RGB(130, 134, 146), 255);
        for (int i = 0; i < 5; i++) {
            int ey = y + 64 + i * 26, on = (i == w->sel);
            if (on) gfx_rrect(x + 8, ey - 4, SIDE - 16, 24, 6, RGB(10, 110, 255), 255);
            gfx_circle(x + 22, ey + 8, 5, on ? 0xFFFFFF : RGB(10, 110, 255), 255);
            gfx_text(FONT_REGULAR, x + 36, ey, fav[i], on ? 0xFFFFFF : RGB(40, 40, 46), 255);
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
        static const char *files[5][3] = {
            { "Receive.app", "Nearby", "" }, { "Notes.txt", "Wallpaper.png", "Todo.md" },
            { "Spec.doc", "Budget.xls", "" }, { "lumen.img", "setup.zip", "" }, { "Terminal", "Notes", "Settings" } };
        for (int i = 0; i < 3; i++) {
            if (!files[w->sel][i][0]) continue;
            int fx = cx + i * 110, fy = cy + 10;
            gfx_rrect_vgrad(fx + 10, fy, 56, 46, 8, RGB(120, 190, 255), RGB(60, 140, 240), 255);
            int tw = gfx_text_w(FONT_SMALL, files[w->sel][i]);
            gfx_text(FONT_SMALL, fx + 38 - tw / 2, fy + 56, files[w->sel][i], RGB(40, 40, 46), 255);
        }
    } else if (a == 1) {
        term_draw(x, y, ww, h, w->max);
    } else if (a == 2) {
        browser_draw(x, y, ww, h, w->max);
    } else if (a == APP_INSTALL) {
        installer_draw(x, y, ww, h);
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
    desktop_dock_rect(&bx, &by, &bw, &bh);
    if (gfx_clip_hit(bx - 20, by - 20, bw + 40, bh + 30)) {
        unsigned run = 0;
        for (int i = 0; i < DOCK_N; i++) if (wins[i].state != CLOSED) run |= 1u << i;
        desktop_dock(run);
    }
    gfx_present_rect(x0, y0, w, h);
    gfx_reset_clip();
}
void wm_redraw(void) { dx0 = 1; dx1 = 0; redraw_rect(0, 0, gfx_w(), gfx_h()); }
void wm_key(char c) {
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
}
