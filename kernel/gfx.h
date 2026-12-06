#pragma once
#include <stdint.h>
#include <stddef.h>
#include "font.h"

#define RGB(r,g,b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

void gfx_init(uint64_t addr, uint32_t pitch, int w, int h, int rs, int gs, int bs);
int  gfx_w(void);
int  gfx_h(void);
void gfx_present(void);
void gfx_save_bg(void);                    /* snapshot backbuffer as wallpaper layer */
void gfx_restore_bg(int x, int y, int w, int h); /* redraw region from snapshot */
void gfx_put(int x, int y, uint32_t c, int a);
void gfx_rect(int x, int y, int w, int h, uint32_t c, int a);
void gfx_rrect(int x, int y, int w, int h, int r, uint32_t c, int a);
void gfx_rrect_vgrad(int x, int y, int w, int h, int r, uint32_t top, uint32_t bot, int a);
/* m: bit0 TL, bit1 TR, bit2 BL, bit3 BR rounded */
void gfx_rrect_ex(int x, int y, int w, int h, int r, uint32_t top, uint32_t bot, int a, int m);
void gfx_circle(int cx, int cy, int r, uint32_t c, int a);
void gfx_shadow(int x, int y, int w, int h, int r, int spread, int dy, int strength);
void gfx_shadow_opaque(int x, int y, int w, int h, int r, int spread, int dy, int strength); /* same, skips the area under the (opaque) body: much faster */
void gfx_text(int f, int x, int y, const char *s, uint32_t c, int a);
int  gfx_text_w(int f, const char *s);
uint32_t gfx_mix(uint32_t a, uint32_t b, int t); /* t 0..255 : a->b */
void gfx_cursor_move(int x, int y);   /* draws pointer straight on the framebuffer */
void gfx_present_rect(int x, int y, int w, int h);   /* copy only this rectangle of the backbuffer to the screen */
void gfx_set_clip(int x, int y, int w, int h);       /* all drawing is clipped to this rectangle ... */
void gfx_reset_clip(void);                           /* ... until reset to the full screen */
int  gfx_clip_hit(int x, int y, int w, int h);       /* does that rectangle touch the clip? (skip drawing if not) */
