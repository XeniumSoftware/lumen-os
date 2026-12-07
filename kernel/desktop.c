#include "desktop.h"
#include "gfx.h"
#include "icons_data.h"

static int blit_icon(const char *name, int dx, int dy, int dsz) {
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

static int glow(int px, int py, int cx, int cy, int R) {
    int dx = px - cx, dy = py - cy;
    long d2 = (long)dx * dx + (long)dy * dy, r2 = (long)R * R;
    if (d2 >= r2) return 0;
    long t = 255 - (long)(d2 * 255 / r2);
    return (int)(t * t / 255);
}

static int wp_id = 0;
void desktop_set_wallpaper(int id) { wp_id = (id >= 0 && id < 4) ? id : 0; }
int  desktop_get_wallpaper(void) { return wp_id; }

void desktop_wallpaper(void) {
    int W = gfx_w(), H = gfx_h();
    uint32_t top = RGB(18, 14, 52), bot = RGB(70, 22, 90);
    if (wp_id == 1) { top = RGB(10, 28, 68); bot = RGB(18, 82, 120); }
    else if (wp_id == 2) { top = RGB(12, 42, 38); bot = RGB(24, 96, 76); }
    else if (wp_id == 3) { top = RGB(16, 18, 24); bot = RGB(36, 40, 52); }
    for (int y = 0; y < H; y++) {
        uint32_t base = gfx_mix(top, bot, y * 255 / H);
        for (int x = 0; x < W; x++) {
            uint32_t c = base;
            if (wp_id == 0) {
                c = gfx_mix(c, RGB(255, 94, 120), glow(x, y, W * 30 / 100, H * 95 / 100, W * 55 / 100) * 200 / 255);
                c = gfx_mix(c, RGB(255, 165, 70),  glow(x, y, W * 85 / 100, H * 100 / 100, W * 45 / 100) * 230 / 255);
                c = gfx_mix(c, RGB(60, 120, 255),  glow(x, y, W * 80 / 100, H * 5 / 100,  W * 50 / 100) * 210 / 255);
                c = gfx_mix(c, RGB(150, 70, 230),  glow(x, y, W * 15 / 100, H * 15 / 100, W * 40 / 100) * 180 / 255);
            } else if (wp_id == 1) {
                c = gfx_mix(c, RGB(50, 180, 255),  glow(x, y, W * 75 / 100, H * 20 / 100, W * 50 / 100) * 160 / 255);
            } else if (wp_id == 2) {
                c = gfx_mix(c, RGB(70, 235, 160),  glow(x, y, W * 35 / 100, H * 25 / 100, W * 55 / 100) * 150 / 255);
            }
            gfx_put(x, y, c, 255);
        }
    }
}

void desktop_menubar(const char *app) {
    int W = gfx_w();
    gfx_rect(0, 0, W, 26, 0x000000, 70);
    gfx_rect(0, 26, W, 1, 0xFFFFFF, 25);
    gfx_circle(22, 14, 6, 0xFFFFFF, 255);
    gfx_circle(26, 7, 2, 0xFFFFFF, 255);
    static const char *items[] = { "File", "Edit", "View", "Go", "Window", "Help" };
    gfx_text(FONT_BOLD, 42, 5, app, 0xFFFFFF, 255);
    int x = 42 + gfx_text_w(FONT_BOLD, app) + 18;
    for (int i = 0; i < 6; i++) { gfx_text(FONT_REGULAR, x, 5, items[i], 0xFFFFFF, 235); x += gfx_text_w(FONT_REGULAR, items[i]) + 18; }
    const char *clock = "Fri 5 Dec  11:38";
    gfx_text(FONT_REGULAR, W - gfx_text_w(FONT_REGULAR, clock) - 14, 5, clock, 0xFFFFFF, 255);
}

struct icon { const char *label; const char *name; uint32_t top, bot; };
static const struct icon ic[DOCK_N] = {
    { "F",  "Finder",         RGB(90, 200, 255),  RGB(20, 100, 235)  },
    { ">_", "Terminal",       RGB(70, 70, 76),    RGB(18, 18, 22)    },
    { "X",  "Xenium Browser", RGB(176, 120, 255), RGB(86, 48, 210)   },
    { "N",  "Notes",          RGB(255, 228, 110), RGB(255, 184, 30)  },
    { "M",  "Music",          RGB(120, 235, 140), RGB(30, 170, 70)   },
    { "G",  "Settings",       RGB(190, 190, 200), RGB(110, 110, 125) },
    { "I",  "Install Lumen",  RGB(255, 150, 120), RGB(215, 55, 95)   },
};

#define TB_ISZ   32
#define TB_IGAP  8
#define START_W  82
#define START_H  32
#define DISP_W   22
#define DISP_H   24
#define TRAY_W   96

static int count_running(unsigned running) {
    int n = 0;
    for (int i = 0; i < DOCK_N; i++) if ((running >> i) & 1) n++;
    return n;
}

static void draw_lumen_logo(int x, int y, int sz) {
    if (blit_icon("lumen", x, y, sz)) return;
    /* Blue diagonal bar '\' */
    for (int i = 2; i <= sz - 3; i++) {
        gfx_rect(x + i - 1, y + i - 1, 3, 3, RGB(40, 130, 255), 255);
    }
    /* Light-blue/white diagonal arrow '/' pointing up-right */
    for (int i = 2; i <= sz - 3; i++) {
        gfx_rect(x + i - 1, y + (sz - 1 - i) - 1, 3, 3, RGB(210, 240, 255), 255);
    }
    /* Arrowhead at top-right */
    gfx_rect(x + sz - 7, y + 1, 6, 2, 0xFFFFFF, 255);
    gfx_rect(x + sz - 3, y + 1, 2, 6, 0xFFFFFF, 255);
}

void desktop_dock_rect(int tb_style, unsigned running, int *bx, int *by, int *bw, int *bh) {
    int W = gfx_w(), H = gfx_h();
    if (tb_style == TB_MACOS) {
        int n = count_running(running);
        int apps_w = n > 0 ? n * TB_ISZ + (n - 1) * TB_IGAP + 12 : 0;
        *bw = 12 + START_W + 8 + DISP_W * 2 + 4 + 12 + apps_w + TRAY_W + 10;
        if (*bw > W - 20) *bw = W - 20;
        *bh = TASKBAR_H;
        *bx = (W - *bw) / 2;
        *by = H - TASKBAR_H - 8;
    } else {
        *bx = 0; *by = H - TASKBAR_H; *bw = W; *bh = TASKBAR_H;
    }
}

int desktop_dock_hit(int px, int py, unsigned running, int tb_style) {
    int bx, by, bw, bh;
    desktop_dock_rect(tb_style, running, &bx, &by, &bw, &bh);
    if (px < bx || py < by || px >= bx + bw || py >= by + bh) return -1;

    int sx = bx + 10, sy = by + (TASKBAR_H - START_H) / 2;
    if (px >= sx && px < sx + START_W && py >= sy && py < sy + START_H) return -3;

    int d1x = sx + START_W + 8, dy = by + (TASKBAR_H - DISP_H) / 2;
    if (px >= d1x && px < d1x + DISP_W && py >= dy && py < dy + DISP_H) return -4;
    int d2x = d1x + DISP_W + 4;
    if (px >= d2x && px < d2x + DISP_W && py >= dy && py < dy + DISP_H) return -5;

    int tray_x = bx + bw - TRAY_W;
    if (px >= tray_x && px < bx + bw && py >= by && py < by + bh) return -6;

    int rx = d2x + DISP_W + 14;
    int ry = by + (TASKBAR_H - TB_ISZ) / 2;
    for (int i = 0; i < DOCK_N; i++) {
        if (!((running >> i) & 1)) continue;
        if (px >= rx && px < rx + TB_ISZ && py >= ry && py < ry + TB_ISZ) return i;
        rx += TB_ISZ + TB_IGAP;
    }
    return -2;
}

void desktop_dock(unsigned running, int start_open, int disp, int tb_style, int bat_pct) {
    int bx, by, bw, bh;
    desktop_dock_rect(tb_style, running, &bx, &by, &bw, &bh);

    if (tb_style == TB_MACOS) {
        gfx_shadow(bx, by, bw, bh, 16, 10, 4, 6);
        gfx_rrect(bx, by, bw, bh, 16, RGB(24, 26, 36), 210);
        gfx_rrect_ex(bx, by, bw, 2, 16, 0xFFFFFF, 0xFFFFFF, 45, 3);
    } else {
        gfx_rect(bx, by, bw, bh, RGB(20, 22, 30), 210);
        gfx_rect(bx, by, bw, 1, 0xFFFFFF, 45);
    }

    /* Start button with custom Lumen OS logo */
    int sx = bx + 10, sy = by + (TASKBAR_H - START_H) / 2;
    gfx_rrect(sx, sy, START_W, START_H, 8,
              start_open ? RGB(80, 140, 255) : 0xFFFFFF, start_open ? 220 : 35);
    draw_lumen_logo(sx + 8, sy + 7, 18);
    gfx_text(FONT_BOLD, sx + 32, sy + 7, "Start", 0xFFFFFF, 245);

    /* 2-Display workspace switcher */
    int d1x = sx + START_W + 8, dy = by + (TASKBAR_H - DISP_H) / 2;
    int d2x = d1x + DISP_W + 4;
    gfx_rrect(d1x, dy, DISP_W, DISP_H, 6, disp == 0 ? RGB(70, 140, 255) : 0xFFFFFF, disp == 0 ? 220 : 28);
    gfx_text(FONT_SMALL, d1x + 7, dy + 4, "1", 0xFFFFFF, 245);
    gfx_rrect(d2x, dy, DISP_W, DISP_H, 6, disp == 1 ? RGB(70, 140, 255) : 0xFFFFFF, disp == 1 ? 220 : 28);
    gfx_text(FONT_SMALL, d2x + 7, dy + 4, "2", 0xFFFFFF, 245);

    /* Divider */
    gfx_rect(d2x + DISP_W + 7, by + 10, 1, TASKBAR_H - 20, 0xFFFFFF, 30);

    /* Only currently running/open apps (no apps pinned by default) */
    static const char *ic_keys[DOCK_N] = { "finder", "terminal", "browser", "notes", "music", "settings", "install" };
    int rx = d2x + DISP_W + 14;
    int ry = by + (TASKBAR_H - TB_ISZ) / 2;
    for (int i = 0; i < DOCK_N; i++) {
        if (!((running >> i) & 1)) continue;
        if (!blit_icon(ic_keys[i], rx, ry, TB_ISZ)) {
            gfx_rrect_vgrad(rx, ry, TB_ISZ, TB_ISZ, 8, ic[i].top, ic[i].bot, 255);
            gfx_rrect_ex(rx, ry, TB_ISZ, TB_ISZ / 2, 8, 0xFFFFFF, 0xFFFFFF, 28, 3);
            int tw = gfx_text_w(FONT_BOLD, ic[i].label);
            gfx_text(FONT_BOLD, rx + (TB_ISZ - tw) / 2, ry + 7, ic[i].label,
                     i == 1 ? RGB(90, 255, 120) : 0xFFFFFF, 255);
        }
        gfx_rrect(rx + TB_ISZ / 2 - 5, by + TASKBAR_H - 4, 10, 2, 1, RGB(120, 200, 255), 235);
        rx += TB_ISZ + TB_IGAP;
    }

    /* Right-side system tray: working battery + clock */
    int tx = bx + bw - TRAY_W + 4;
    int by_bat = by + (TASKBAR_H - 12) / 2;
    gfx_rrect(tx, by_bat, 24, 12, 3, 0xFFFFFF, 190);
    gfx_rect(tx + 24, by_bat + 3, 2, 6, 0xFFFFFF, 190);
    int fill_w = (bat_pct * 20) / 100;
    if (fill_w < 2) fill_w = 2;
    uint32_t bat_col = bat_pct > 25 ? RGB(80, 225, 120) : RGB(255, 170, 50);
    gfx_rrect(tx + 2, by_bat + 2, fill_w, 8, 2, bat_col, 255);

    const char *tray = "11:38";
    gfx_text(FONT_REGULAR, tx + 34, by + (TASKBAR_H - 18) / 2, tray, 0xFFFFFF, 235);
}

/* ---- Start Menu ---- */
#define SM_W 236
#define SM_H 308
#define SM_ROW 34

void desktop_start_rect(int *x, int *y, int *w, int *h) {
    *x = 10; *y = gfx_h() - TASKBAR_H - SM_H - 12; *w = SM_W; *h = SM_H;
}

int desktop_start_hit(int px, int py) {
    int sx, sy, sw, sh;
    desktop_start_rect(&sx, &sy, &sw, &sh);
    if (px < sx || py < sy || px >= sx + sw || py >= sy + sh) return -1;
    int top = sy + 48;
    for (int i = 0; i < DOCK_N; i++) {
        int ry = top + i * SM_ROW;
        if (py >= ry && py < ry + SM_ROW) return i;
    }
    return -2;
}

void desktop_start_menu(void) {
    int sx, sy, sw, sh;
    desktop_start_rect(&sx, &sy, &sw, &sh);
    gfx_shadow(sx, sy, sw, sh, 14, 12, 4, 6);
    gfx_rrect(sx, sy, sw, sh, 14, RGB(28, 30, 40), 240);
    gfx_rrect_ex(sx, sy, sw, 2, 14, 0xFFFFFF, 0xFFFFFF, 40, 3);
    draw_lumen_logo(sx + 16, sy + 12, 18);
    gfx_text(FONT_BOLD, sx + 42, sy + 12, "Lumen OS", 0xFFFFFF, 250);
    gfx_rect(sx + 14, sy + 38, sw - 28, 1, 0xFFFFFF, 25);

    static const char *ic_keys[DOCK_N] = { "finder", "terminal", "browser", "notes", "music", "settings", "install" };
    int top = sy + 48;
    for (int i = 0; i < DOCK_N; i++) {
        int ry = top + i * SM_ROW;
        if (!blit_icon(ic_keys[i], sx + 16, ry + 5, 24)) {
            gfx_rrect_vgrad(sx + 16, ry + 5, 24, 24, 6, ic[i].top, ic[i].bot, 255);
            int tw = gfx_text_w(FONT_SMALL, ic[i].label);
            gfx_text(FONT_SMALL, sx + 16 + (24 - tw) / 2, ry + 10, ic[i].label,
                     i == 1 ? RGB(90, 255, 120) : 0xFFFFFF, 255);
        }
        gfx_text(FONT_REGULAR, sx + 50, ry + 8, ic[i].name, 0xFFFFFF, 235);
    }
}

/* ---- RMB Context Menu ---- */
#define CTX_W 176
#define CTX_N 6
#define CTX_ROW 28
#define CTX_H (CTX_N * CTX_ROW + 12)

void desktop_ctx_rect(int mx, int my, int *x, int *y, int *w, int *h) {
    int W = gfx_w(), H = gfx_h() - TASKBAR_H - 8;
    if (mx + CTX_W > W - 4) mx = W - CTX_W - 4;
    if (my + CTX_H > H - 4) my = H - CTX_H - 4;
    if (mx < 4) mx = 4;
    if (my < 28) my = 28;
    *x = mx; *y = my; *w = CTX_W; *h = CTX_H;
}

int desktop_ctx_hit(int px, int py, int mx, int my) {
    int cx, cy, cw, ch;
    desktop_ctx_rect(mx, my, &cx, &cy, &cw, &ch);
    if (px < cx || py < cy || px >= cx + cw || py >= cy + ch) return -1;
    int idx = (py - (cy + 6)) / CTX_ROW;
    if (idx >= 0 && idx < CTX_N) return idx;
    return -2;
}

void desktop_ctx_menu(int mx, int my) {
    static const char *labels[CTX_N] = {
        "New File", "New Folder", "Open Terminal", "Open Browser", "Settings", "Refresh"
    };
    int cx, cy, cw, ch;
    desktop_ctx_rect(mx, my, &cx, &cy, &cw, &ch);
    gfx_shadow(cx, cy, cw, ch, 10, 8, 3, 6);
    gfx_rrect(cx, cy, cw, ch, 10, RGB(32, 34, 44), 242);
    gfx_rrect_ex(cx, cy, cw, 2, 10, 0xFFFFFF, 0xFFFFFF, 35, 3);
    for (int i = 0; i < CTX_N; i++) {
        int ry = cy + 6 + i * CTX_ROW;
        gfx_text(FONT_REGULAR, cx + 14, ry + 5, labels[i], 0xFFFFFF, 235);
    }
}

/* ---- Windows 11-style Quick Settings Popup ---- */
#define QS_W 284
#define QS_H 296

void desktop_qs_rect(int *x, int *y, int *w, int *h) {
    *x = gfx_w() - QS_W - 12;
    *y = gfx_h() - TASKBAR_H - QS_H - 12;
    *w = QS_W; *h = QS_H;
}

int desktop_qs_drag(int px, int py, struct desktop_qs *qs, int which) {
    (void)py;
    int qx, qy, qw, qh;
    desktop_qs_rect(&qx, &qy, &qw, &qh);
    int sx = qx + 16, sw = qw - 32;
    int pct = ((px - sx) * 100) / sw;
    if (which == 2) {
        if (pct < 5) pct = 5;
        if (pct > 100) pct = 100;
        if (qs->bright != pct) { qs->bright = pct; return 1; }
    } else if (which == 3) {
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        if (qs->vol != pct) { qs->vol = pct; return 1; }
    }
    return 0;
}

int desktop_qs_hit(int px, int py, struct desktop_qs *qs) {
    int qx, qy, qw, qh;
    desktop_qs_rect(&qx, &qy, &qw, &qh);
    if (px < qx || py < qy || px >= qx + qw || py >= qy + qh) return 0;

    if (qs->wifi_page) {
        if (py >= qy + 12 && py < qy + 42 && px < qx + 110) {
            qs->wifi_page = 0;
            return 1;
        }
        for (int i = 0; i < 4; i++) {
            int ry = qy + 52 + i * 38;
            if (py >= ry && py < ry + 34) {
                qs->wifi_sel = i;
                qs->wifi = 1;
                return 1;
            }
        }
        return 1;
    }

    /* 2x3 toggle tiles */
    int tw = 80, th = 44, gap = 8, gx = qx + 14, gy = qy + 16;
    for (int r = 0; r < 2; r++) {
        for (int c = 0; c < 3; c++) {
            int tx = gx + c * (tw + gap), ty = gy + r * (th + gap);
            if (px >= tx && px < tx + tw && py >= ty && py < ty + th) {
                int idx = r * 3 + c;
                if (idx == 0) {
                    if (px >= tx + tw - 22) qs->wifi_page = 1;
                    else qs->wifi = !qs->wifi;
                }
                else if (idx == 1) qs->bt = !qs->bt;
                else if (idx == 2) qs->airplane = !qs->airplane;
                else if (idx == 3) qs->saver = !qs->saver;
                else if (idx == 4) qs->night = !qs->night;
                else if (idx == 5) qs->hotspot = !qs->hotspot;
                return 1;
            }
        }
    }

    /* Brightness & Volume sliders */
    int sx = qx + 16, sw = qw - 32;
    if (px >= sx && px < sx + sw) {
        int b_y = qy + 132, v_y = qy + 174;
        if (py >= b_y - 6 && py < b_y + 18) { desktop_qs_drag(px, py, qs, 2); return 2; }
        if (py >= v_y - 6 && py < v_y + 18) { desktop_qs_drag(px, py, qs, 3); return 3; }
    }

    /* Taskbar style toggle row */
    int ts_y = qy + 214;
    if (px >= qx + 14 && px < qx + qw - 14 && py >= ts_y && py < ts_y + 32) {
        qs->tb_style = (qs->tb_style == TB_WINDOWS) ? TB_MACOS : TB_WINDOWS;
        return 1;
    }
    return 1;
}

void desktop_qs_menu(const struct desktop_qs *qs) {
    static const char *toggles[6] = { "Wi-Fi", "Bluetooth", "Airplane", "Bat Saver", "Night", "Hotspot" };
    static const char *nets[4] = { "Lumen-5G", "HomeNet", "Cafe-Guest", "Pixel-Hotspot" };
    const int vals[6] = { qs->wifi, qs->bt, qs->airplane, qs->saver, qs->night, qs->hotspot };
    int qx, qy, qw, qh;
    desktop_qs_rect(&qx, &qy, &qw, &qh);
    gfx_shadow(qx, qy, qw, qh, 14, 12, 4, 6);
    gfx_rrect(qx, qy, qw, qh, 14, RGB(28, 30, 40), 242);
    gfx_rrect_ex(qx, qy, qw, 2, 14, 0xFFFFFF, 0xFFFFFF, 40, 3);

    if (qs->wifi_page) {
        gfx_text(FONT_BOLD, qx + 16, qy + 16, "<  Wi-Fi Networks", 0xFFFFFF, 245);
        gfx_rect(qx + 14, qy + 42, qw - 28, 1, 0xFFFFFF, 25);
        for (int i = 0; i < 4; i++) {
            int ry = qy + 52 + i * 38, on = (qs->wifi && qs->wifi_sel == i);
            gfx_rrect(qx + 14, ry, qw - 28, 34, 8, on ? RGB(65, 135, 255) : 0xFFFFFF, on ? 225 : 24);
            gfx_text(FONT_REGULAR, qx + 26, ry + 8, nets[i], 0xFFFFFF, 245);
            if (on) gfx_text(FONT_SMALL, qx + qw - 86, ry + 10, "Connected", RGB(210, 240, 255), 240);
        }
        return;
    }

    int tw = 80, th = 44, gap = 8, gx = qx + 14, gy = qy + 16;
    for (int r = 0; r < 2; r++) {
        for (int c = 0; c < 3; c++) {
            int idx = r * 3 + c;
            int tx = gx + c * (tw + gap), ty = gy + r * (th + gap);
            gfx_rrect(tx, ty, tw, th, 8,
                      vals[idx] ? RGB(65, 135, 255) : 0xFFFFFF, vals[idx] ? 235 : 28);
            gfx_text(FONT_SMALL, tx + 8, ty + 14, toggles[idx], 0xFFFFFF, 245);
            if (idx == 0) gfx_text(FONT_SMALL, tx + tw - 14, ty + 14, ">", 0xFFFFFF, 200);
        }
    }

    /* Sliders */
    int sx = qx + 16, sw = qw - 32;
    gfx_text(FONT_SMALL, sx, qy + 114, "Brightness", RGB(180, 185, 200), 240);
    gfx_rrect(sx, qy + 134, sw, 6, 3, 0xFFFFFF, 40);
    gfx_rrect(sx, qy + 134, (sw * qs->bright) / 100, 6, 3, RGB(80, 150, 255), 245);

    gfx_text(FONT_SMALL, sx, qy + 156, "Volume", RGB(180, 185, 200), 240);
    gfx_rrect(sx, qy + 176, sw, 6, 3, 0xFFFFFF, 40);
    gfx_rrect(sx, qy + 176, (sw * qs->vol) / 100, 6, 3, RGB(80, 150, 255), 245);

    /* Taskbar style toggle */
    int ts_y = qy + 214;
    gfx_rrect(qx + 14, ts_y, qw - 28, 32, 8, 0xFFFFFF, 28);
    gfx_text(FONT_SMALL, qx + 24, ts_y + 8,
             qs->tb_style == TB_WINDOWS ? "Taskbar: Windows" : "Taskbar: macOS Dock",
             0xFFFFFF, 240);

    /* Footer */
    gfx_rect(qx + 14, qy + 256, qw - 28, 1, 0xFFFFFF, 25);
    char bat[24];
    int p = qs->bat_pct, k = 0;
    const char *pfx = "Battery: ";
    while (pfx[k]) { bat[k] = pfx[k]; k++; }
    if (p >= 100) { bat[k++] = '1'; bat[k++] = '0'; bat[k++] = '0'; }
    else if (p >= 10) { bat[k++] = '0' + p / 10; bat[k++] = '0' + p % 10; }
    else { bat[k++] = '0' + p; }
    bat[k++] = '%'; bat[k] = 0;
    gfx_text(FONT_SMALL, qx + 16, qy + 266, bat, RGB(120, 225, 145), 245);
}
