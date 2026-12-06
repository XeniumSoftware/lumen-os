#include "gfx.h"

#define MAXW 1920
#define MAXH 1200
static uint32_t back[MAXW * MAXH];
static uint32_t bg[MAXW * MAXH];
static uint8_t *fb_addr;
static uint32_t fb_pitch;
static int fb_rs, fb_gs, fb_bs;
static int W, H;
static int clx0, cly0, clx1, cly1;          /* clip rectangle (end exclusive); every primitive honours it */

void gfx_init(uint64_t addr, uint32_t pitch, int w, int h, int rs, int gs, int bs) {
    fb_addr = (uint8_t *)(uintptr_t)addr; fb_pitch = pitch; fb_rs = rs; fb_gs = gs; fb_bs = bs;
    W = w; H = h;
    if (W > MAXW) W = MAXW;
    if (H > MAXH) H = MAXH;
    clx0 = 0; cly0 = 0; clx1 = W; cly1 = H;
}
void gfx_set_clip(int x, int y, int w, int h) {
    clx0 = x < 0 ? 0 : x; cly0 = y < 0 ? 0 : y;
    clx1 = x + w > W ? W : x + w; cly1 = y + h > H ? H : y + h;
}
void gfx_reset_clip(void) { clx0 = 0; cly0 = 0; clx1 = W; cly1 = H; }
int gfx_clip_hit(int x, int y, int w, int h) { return x < clx1 && y < cly1 && x + w > clx0 && y + h > cly0; }
int gfx_w(void) { return W; }
int gfx_h(void) { return H; }

static int cur_x = -100, cur_y = -100, cur_vis;
static void cursor_draw(void);
void gfx_present_rect(int x, int y, int w, int h) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
    if (w <= 0 || h <= 0) return;
    int rs = fb_rs, gs = fb_gs, bs = fb_bs;
    int std = (rs == 16 && gs == 8 && bs == 0);
    for (int j = y; j < y + h; j++) {
        uint32_t *d = (uint32_t *)(fb_addr + (size_t)j * fb_pitch) + x;
        const uint32_t *s = &back[j * MAXW + x];
        if (std) { unsigned long n = (unsigned long)w; asm volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(n) :: "memory"); }
        else for (int i = 0; i < w; i++) {
            uint32_t p = s[i];
            d[i] = (((p >> 16) & 255) << rs) | (((p >> 8) & 255) << gs) | ((p & 255) << bs);
        }
    }
    if (cur_vis) cursor_draw();
}
void gfx_present(void) { gfx_present_rect(0, 0, W, H); }

void gfx_save_bg(void) { for (int i = 0; i < MAXW * H; i++) bg[i] = back[i]; }
void gfx_restore_bg(int x, int y, int w, int h) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
    if (w <= 0 || h <= 0) return;
    for (int j = y; j < y + h; j++) {
        uint32_t *d = &back[j * MAXW + x]; const uint32_t *s = &bg[j * MAXW + x]; unsigned long n = (unsigned long)w;
        asm volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(n) :: "memory");
    }
}

static inline uint32_t div255(uint32_t v) { v += 128; return (v + (v >> 8)) >> 8; }
static inline uint32_t blend(uint32_t d, uint32_t s, int a) {
    if (a >= 255) return s;
    if (a <= 0) return d;
    uint32_t ia = 255 - a;
    uint32_t r = div255(((s >> 16) & 255) * a + ((d >> 16) & 255) * ia);
    uint32_t g = div255(((s >> 8) & 255) * a + ((d >> 8) & 255) * ia);
    uint32_t b = div255((s & 255) * a + (d & 255) * ia);
    return (r << 16) | (g << 8) | b;
}
uint32_t gfx_mix(uint32_t a, uint32_t b, int t) { return blend(a, b, t); }

void gfx_put(int x, int y, uint32_t c, int a) {
    if (x < clx0 || y < cly0 || x >= clx1 || y >= cly1) return;
    back[y * MAXW + x] = blend(back[y * MAXW + x], c, a);
}

void gfx_rect(int x, int y, int w, int h, uint32_t c, int a) {
    int x0 = x < clx0 ? clx0 : x, x1 = x + w > clx1 ? clx1 : x + w;
    int y0 = y < cly0 ? cly0 : y, y1 = y + h > cly1 ? cly1 : y + h;
    for (int j = y0; j < y1; j++) {
        uint32_t *p = &back[j * MAXW];
        if (a >= 255) for (int i = x0; i < x1; i++) p[i] = c;
        else for (int i = x0; i < x1; i++) p[i] = blend(p[i], c, a);
    }
}

static uint32_t isqrt(uint32_t n) {
    uint32_t r = 0, bit = 1u << 30;
    while (bit > n) bit >>= 2;
    while (bit) { if (n >= r + bit) { n -= r + bit; r = (r >> 1) + bit; } else r >>= 1; bit >>= 2; }
    return r;
}

/* coverage 0..255 of pixel (px,py) inside rounded rect */
static int rr_cov(int px, int py, int x, int y, int w, int h, int r, int m) {
    int cx, cy, ci;
    if (px < x + r) { cx = x + r; ci = 0; } else if (px >= x + w - r) { cx = x + w - r - 1; ci = 1; } else return 255;
    if (py < y + r) cy = y + r; else if (py >= y + h - r) { cy = y + h - r - 1; ci += 2; } else return 255;
    if (!(m & (1 << ci))) return 255;
    int ox = (px - cx) * 16, oy = (py - cy) * 16;
    int d = (int)isqrt((uint32_t)(ox * ox + oy * oy));
    int c = r * 16 - d + 8;
    if (c <= 0) return 0;
    if (c >= 16) return 255;
    return c * 255 / 16;
}

void gfx_rrect_ex(int x, int y, int w, int h, int r, uint32_t top, uint32_t bot, int a, int m) {
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    int j0 = cly0 - y > 0 ? cly0 - y : 0, j1 = cly1 - y < h ? cly1 - y : h;
    int i0 = clx0 - x > 0 ? clx0 - x : 0, i1 = clx1 - x < w ? clx1 - x : w;
    for (int j = j0; j < j1; j++) {
        uint32_t c = top == bot ? top : gfx_mix(top, bot, h > 1 ? j * 255 / (h - 1) : 0);
        int corner_row = (j < r || j >= h - r) && m;
        uint32_t *p = &back[(y + j) * MAXW + x];
        for (int i = i0; i < i1; i++) {
            int cv = 255;
            if (corner_row && (i < r || i >= w - r)) cv = rr_cov(x + i, y + j, x, y, w, h, r, m);
            if (!cv) continue;
            int al = cv == 255 ? a : cv * a / 255;
            p[i] = al >= 255 ? c : blend(p[i], c, al);
        }
    }
}
void gfx_rrect_vgrad(int x, int y, int w, int h, int r, uint32_t top, uint32_t bot, int a) {
    gfx_rrect_ex(x, y, w, h, r, top, bot, a, 15);
}
void gfx_rrect(int x, int y, int w, int h, int r, uint32_t c, int a) {
    gfx_rrect_vgrad(x, y, w, h, r, c, c, a);
}

void gfx_circle(int cx, int cy, int r, uint32_t c, int a) {
    gfx_rrect(cx - r, cy - r, r * 2, r * 2, r, c, a);
}

static void shadow_impl(int x, int y, int w, int h, int r, int spread, int dy, int strength, int skip_body) {
    /* Same look as stacking `spread` translucent rounded rects, computed per pixel from the distance to the
     * shifted body. Pixels under the opaque window body are skipped. */
    static uint8_t tab[66]; static int t_spread = -1, t_strength = -1;
    if (spread > 64) spread = 64;
    if (t_spread != spread || t_strength != strength) {
        long a = 0; tab[0] = 0;                                 /* 16.8 fixed point: strengths are tiny (4..6 of 255) */
        for (int n = 1; n <= spread; n++) { a += (((255L << 8) - a) * strength) / 255; tab[n] = (uint8_t)((a + 128) >> 8); }
        t_spread = spread; t_strength = strength;
    }
    int sx0 = x, sy0 = y + dy, sx1 = x + w, sy1 = y + dy + h;
    int ix0 = sx0 + r, iy0 = sy0 + r, ix1 = sx1 - r - 1, iy1 = sy1 - r - 1;       /* inner (corner-centre) rectangle */
    int bx0 = x - spread, by0 = y - spread + (dy < 0 ? dy : 0), bx1 = x + w + spread, by1 = y + h + spread + (dy > 0 ? dy : 0);
    if (bx0 < clx0) bx0 = clx0;
    if (by0 < cly0) by0 = cly0;
    if (bx1 > clx1) bx1 = clx1;
    if (by1 > cly1) by1 = cly1;
    for (int py = by0; py < by1; py++) {
        int ddy = py < iy0 ? iy0 - py : py > iy1 ? py - iy1 : 0;
        int in_body_row = py >= y && py < y + h;
        uint32_t *p = &back[py * MAXW];
        for (int px = bx0; px < bx1; px++) {
            if (skip_body && in_body_row && px >= x && px < x + w) { px = x + w - 1; continue; }
            int ddx = px < ix0 ? ix0 - px : px > ix1 ? px - ix1 : 0;
            int d = (ddx && ddy) ? (int)isqrt((uint32_t)(ddx * ddx + ddy * ddy)) - r : ddx + ddy - r;
            if (d < 1) d = 1;
            int n = spread - d + 1;
            if (n <= 0) continue;
            uint32_t q = blend(p[px], 0x000000, tab[n]);
            int k = n >> 1;                                 /* stacked layers each round down; reproduce that slight extra darkening */
            int rr = (int)((q >> 16) & 255) - k, gg = (int)((q >> 8) & 255) - k, bb = (int)(q & 255) - k;
            p[px] = ((uint32_t)(rr < 0 ? 0 : rr) << 16) | ((uint32_t)(gg < 0 ? 0 : gg) << 8) | (uint32_t)(bb < 0 ? 0 : bb);
        }
    }
}
void gfx_shadow(int x, int y, int w, int h, int r, int spread, int dy, int strength) { shadow_impl(x, y, w, h, r, spread, dy, strength, 0); }
void gfx_shadow_opaque(int x, int y, int w, int h, int r, int spread, int dy, int strength) { shadow_impl(x, y, w, h, r, spread, dy, strength, 1); }

int gfx_text_w(int f, const char *s) {
    int w = 0;
    for (; *s; s++) if (*s >= 32 && *s < 127) w += fonts[f].gl[*s - 32].adv;
    return w;
}

void gfx_text(int f, int x, int y, const char *s, uint32_t c, int a) {
    const struct font *F = &fonts[f];
    if (y + F->h <= cly0 || y >= cly1) return;
    for (; *s; s++) {
        if (*s < 32 || *s > 126) continue;
        const struct glyph *g = &F->gl[*s - 32];
        if (x < clx1 && x + g->w > clx0) {
            const unsigned char *p = F->px + g->off;
            int j0 = cly0 - y > 0 ? cly0 - y : 0, j1 = cly1 - y < F->h ? cly1 - y : F->h;
            for (int j = j0; j < j1; j++)
                for (int i = 0; i < g->w; i++) {
                    int v = p[j * g->w + i];
                    if (v) gfx_put(x + i, y + j, c, v * a / 255);
                }
        }
        x += g->adv;
        if (x >= clx1) break;
    }
}

/* ---- hardware-style pointer: drawn on the framebuffer, backbuffer stays clean ---- */
#define CW 12
#define CH 19
static const char *cur_img[CH] = {
    "X           ", "XX          ", "XoX         ", "XooX        ", "XoooX       ",
    "XooooX      ", "XoooooX     ", "XooooooX    ", "XoooooooX   ", "XooooooooX  ",
    "XoooooooooX ", "XooooooXXXXX", "XoooXooX    ", "XooX XooX   ", "XoX  XooX   ",
    "XX    XooX  ", "X     XooX  ", "       XX   ", "            ",
};
static inline uint32_t fbpack(uint32_t p) {
    return (((p >> 16) & 255) << fb_rs) | (((p >> 8) & 255) << fb_gs) | ((p & 255) << fb_bs);
}
static void cursor_restore(void) {
    for (int j = 0; j < CH; j++) for (int i = 0; i < CW; i++) {
        int x = cur_x + i, y = cur_y + j;
        if (x < 0 || y < 0 || x >= W || y >= H) continue;
        *(uint32_t *)(fb_addr + (size_t)y * fb_pitch + x * 4) = fbpack(back[y * MAXW + x]);
    }
}
static void cursor_draw(void) {
    for (int j = 0; j < CH; j++) for (int i = 0; i < CW; i++) {
        char c = cur_img[j][i];
        if (c != 'X' && c != 'o') continue;
        int x = cur_x + i, y = cur_y + j;
        if (x < 0 || y < 0 || x >= W || y >= H) continue;
        *(uint32_t *)(fb_addr + (size_t)y * fb_pitch + x * 4) = fbpack(c == 'X' ? 0x000000 : 0xFFFFFF);
    }
}
void gfx_cursor_move(int x, int y) {
    if (cur_vis) cursor_restore();
    cur_x = x; cur_y = y; cur_vis = 1;
    cursor_draw();
}
