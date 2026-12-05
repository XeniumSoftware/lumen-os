#pragma once
#include <stddef.h>
void shell_init(void);
void term_putn(const char *s, size_t n);
void term_key(char c);
void term_draw(int x, int y, int w, int h, int maxed);
