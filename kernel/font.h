#pragma once
enum { FONT_REGULAR, FONT_BOLD, FONT_SMALL, FONT_TITLE, FONT_COUNT };
struct glyph { unsigned int off; unsigned char w, adv; };
struct font { const unsigned char *px; const struct glyph *gl; unsigned char h, asc; };
extern const struct font fonts[FONT_COUNT];
