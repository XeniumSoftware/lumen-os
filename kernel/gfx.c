#include "gfx.h"

#define MAXW 1920
#define MAXH 1200
static uint32_t back[MAXW * MAXH];
static uint32_t bg[MAXW * MAXH];
static uint8_t *fb_addr;
static uint32_t fb_pitch;
static int fb_rs, fb_gs, fb_bs;
static int W, H;

void gfx_init(uint64_t addr, uint32_t pitch, int w, int h, int rs, int gs, int bs) {
    fb_addr = (uint8_t *)(uintptr_t)addr; fb_pitch = pitch; fb_rs = rs; fb_gs = gs; fb_bs = bs;
    W = w; H = h;
    if (W > MAXW) W = MAXW;
    if (H > MAXH) H = MAXH;
}
int gfx_w(void) { return W; }
int gfx_h(void) { return H; }

static int cur_x = -100, cur_y = -100, cur_vis;
static void cursor_draw(void);
void gfx_present(void) {
    uint8_t *dst = fb_addr;
    int rs = fb_rs, gs = fb_gs, bs = fb_bs;
    int std = (rs == 16 && gs == 8 && bs == 0);
    for (int y = 0; y < H; y++) {
        uint32_t *d = (uint32_t *)(dst + (size_t)y * fb_pitch);
        uint32_t *s = &back[y * MAXW];
        if (std) { for (int x = 0; x < W; x++) d[x] = s[x]; }
        else for (int x = 0; x < W; x++) {
            uint32_t p = s[x];
            d[x] = (((p >> 16) & 255) << rs) | (((p >> 8) & 255) << gs) | ((p & 255) << bs);
        }
    }
    if (cur_vis) cursor_draw();
}

void gfx_save_bg(void) { for (int i = 0; i < MAXW * H; i++) bg[i] = back[i]; }
void gfx_restore_bg(int x, int y, int w, int h) {
    for (int j = y; j < y + h; j++) {
        if (j < 0 || j >= H) continue;
        for (int i = x; i < x + w; i++) if (i >= 0 && i < W) back[j * MAXW + i] = bg[j * MAXW + i];
    }
}

static inline uint32_t blend(uint32_t d, uint32_t s, int a) {
    if (a >= 255) return s;
    if (a <= 0) return d;
    int ia = 255 - a;
    uint32_t r = (((s >> 16) & 255) * a + ((d >> 16) & 255) * ia) / 255;
    uint32_t g = (((s >> 8) & 255) * a + ((d >> 8) & 255) * ia) / 255;
    uint32_t b = ((s & 255) * a + (d & 255) * ia) / 255;
    return (r << 16) | (g << 8) | b;
}
uint32_t gfx_mix(uint32_t a, uint32_t b, int t) { return blend(a, b, t); }

void gfx_put(int x, int y, uint32_t c, int a) {
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    back[y * MAXW + x] = blend(back[y * MAXW + x], c, a);
}

void gfx_rect(int x, int y, int w, int h, uint32_t c, int a) {
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) gfx_put(i, j, c, a);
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
    for (int j = 0; j < h; j++) {
        uint32_t c = gfx_mix(top, bot, h > 1 ? j * 255 / (h - 1) : 0);
        for (int i = 0; i < w; i++) {
            int cv = rr_cov(x + i, y + j, x, y, w, h, r, m);
            if (cv) gfx_put(x + i, y + j, c, cv * a / 255);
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

void gfx_shadow(int x, int y, int w, int h, int r, int spread, int dy, int strength) {
    for (int i = spread; i >= 1; i--)
        gfx_rrect(x - i, y - i + dy, w + 2 * i, h + 2 * i, r + i, 0x000000, strength);
}

int gfx_text_w(int f, const char *s) {
    int w = 0;
    for (; *s; s++) if (*s >= 32 && *s < 127) w += fonts[f].gl[*s - 32].adv;
    return w;
}

void gfx_text(int f, int x, int y, const char *s, uint32_t c, int a) {
    const struct font *F = &fonts[f];
    for (; *s; s++) {
        if (*s < 32 || *s > 126) continue;
        const struct glyph *g = &F->gl[*s - 32];
        const unsigned char *p = F->px + g->off;
        for (int j = 0; j < F->h; j++)
            for (int i = 0; i < g->w; i++) {
                int v = p[j * g->w + i];
                if (v) gfx_put(x + i, y + j, c, v * a / 255);
            }
        x += g->adv;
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
