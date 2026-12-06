#include "desktop.h"
#include "gfx.h"

static int glow(int px, int py, int cx, int cy, int R) {
    /* 0..255 falloff, squared for softness */
    int dx = px - cx, dy = py - cy;
    long d2 = (long)dx * dx + (long)dy * dy, r2 = (long)R * R;
    if (d2 >= r2) return 0;
    long t = 255 - (long)(d2 * 255 / r2);
    return (int)(t * t / 255);
}

void desktop_wallpaper(void) {
    int W = gfx_w(), H = gfx_h();
    for (int y = 0; y < H; y++) {
        uint32_t base = gfx_mix(RGB(18, 14, 52), RGB(70, 22, 90), y * 255 / H);
        for (int x = 0; x < W; x++) {
            uint32_t c = base;
            c = gfx_mix(c, RGB(255, 94, 120), glow(x, y, W * 30 / 100, H * 95 / 100, W * 55 / 100) * 200 / 255);
            c = gfx_mix(c, RGB(255, 165, 70),  glow(x, y, W * 85 / 100, H * 100 / 100, W * 45 / 100) * 230 / 255);
            c = gfx_mix(c, RGB(60, 120, 255),  glow(x, y, W * 80 / 100, H * 5 / 100,  W * 50 / 100) * 210 / 255);
            c = gfx_mix(c, RGB(150, 70, 230),  glow(x, y, W * 15 / 100, H * 15 / 100, W * 40 / 100) * 180 / 255);
            gfx_put(x, y, c, 255);
        }
    }
}

void desktop_menubar(const char *app) {
    int W = gfx_w();
    gfx_rect(0, 0, W, 26, 0x000000, 70);
    gfx_rect(0, 26, W, 1, 0xFFFFFF, 25);
    /* logo: stylised leaf-and-orb */
    gfx_circle(22, 14, 6, 0xFFFFFF, 255);
    gfx_circle(26, 7, 2, 0xFFFFFF, 255);
    static const char *items[] = { "File", "Edit", "View", "Go", "Window", "Help" };
    gfx_text(FONT_BOLD, 42, 5, app, 0xFFFFFF, 255);
    int x = 42 + gfx_text_w(FONT_BOLD, app) + 18;
    for (int i = 0; i < 6; i++) { gfx_text(FONT_REGULAR, x, 5, items[i], 0xFFFFFF, 235); x += gfx_text_w(FONT_REGULAR, items[i]) + 18; }
    const char *clock = "Fri 5 Dec  11:38";
    gfx_text(FONT_REGULAR, W - gfx_text_w(FONT_REGULAR, clock) - 14, 5, clock, 0xFFFFFF, 255);
    /* status glyphs: battery + wifi arcs */
    int bx = W - gfx_text_w(FONT_REGULAR, clock) - 58;
    gfx_rrect(bx, 9, 22, 11, 3, 0xFFFFFF, 200);
    gfx_rrect(bx + 2, 11, 14, 7, 2, 0x000000, 160);
    gfx_rrect(bx + 2, 11, 14, 7, 2, 0xFFFFFF, 255);
    gfx_rect(bx + 23, 12, 2, 5, 0xFFFFFF, 200);
}

struct icon { const char *label; uint32_t top, bot; };
#define DSZ 58
#define DGAP 12
#define DPAD 12
static void dock_geom(int *bx, int *by, int *bw, int *bh) {
    *bw = DOCK_N * DSZ + (DOCK_N - 1) * DGAP + DPAD * 2; *bh = DSZ + DPAD * 2 - 4;
    *bx = (gfx_w() - *bw) / 2; *by = gfx_h() - *bh - 10;
}
void desktop_dock_rect(int *bx, int *by, int *bw, int *bh) { dock_geom(bx, by, bw, bh); }
int desktop_dock_hit(int px, int py) {
    int bx, by, bw, bh; dock_geom(&bx, &by, &bw, &bh);
    if (px < bx || py < by || px >= bx + bw || py >= by + bh) return -1;
    for (int i = 0; i < DOCK_N; i++) {
        int x = bx + DPAD + i * (DSZ + DGAP), y = by + DPAD - 4;
        if (px >= x && px < x + DSZ && py >= y && py < y + DSZ) return i;
    }
    return -2;
}

void desktop_dock(unsigned running) {
    static const struct icon ic[] = {
        { "F",  RGB(90, 200, 255), RGB(20, 100, 235) },
        { ">_", RGB(70, 70, 76),   RGB(18, 18, 22)   },
        { "X",  RGB(176, 120, 255), RGB(86, 48, 210) },
        { "N",  RGB(255, 228, 110), RGB(255, 184, 30) },
        { "M",  RGB(120, 235, 140), RGB(30, 170, 70)  },
        { "G",  RGB(190, 190, 200), RGB(110, 110, 125) },
        { "I",  RGB(255, 150, 120), RGB(215, 55, 95)   },
    };
    int n = DOCK_N, sz = DSZ, gap = DGAP, pad = DPAD;
    int bx, by, bw, bh; dock_geom(&bx, &by, &bw, &bh);
    gfx_shadow(bx, by, bw, bh, 22, 10, 4, 6);
    gfx_rrect(bx, by, bw, bh, 22, 0xFFFFFF, 70);
    gfx_rrect_ex(bx, by, bw, 2, 22, 0xFFFFFF, 0xFFFFFF, 60, 3); /* top rim light */
    for (int i = 0; i < n; i++) {
        int x = bx + pad + i * (sz + gap), y = by + pad - 4;
        gfx_shadow(x, y, sz, sz, 14, 4, 2, 7);
        gfx_rrect_vgrad(x, y, sz, sz, 14, ic[i].top, ic[i].bot, 255);
        gfx_rrect_ex(x, y, sz, sz / 2, 14, 0xFFFFFF, 0xFFFFFF, 28, 3);
        int tw = gfx_text_w(FONT_TITLE, ic[i].label);
        gfx_text(FONT_TITLE, x + (sz - tw) / 2, y + (sz - 30) / 2, ic[i].label, i == 1 ? RGB(90, 255, 120) : 0xFFFFFF, 255);
        if ((running >> i) & 1) gfx_circle(x + sz / 2, by + bh - 5, 2, 0xFFFFFF, 220);
    }
}

