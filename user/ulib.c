#include "ulib.h"
#include <stdarg.h>

void *memcpy(void *d, const void *s, size_t n) { uint8_t *a = d; const uint8_t *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, size_t n) { uint8_t *a = d; while (n--) *a++ = (uint8_t)c; return d; }
void *memmove(void *d, const void *s, size_t n) {
    uint8_t *a = d; const uint8_t *b = s;
    if (a < b) while (n--) *a++ = *b++; else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
void puts(const char *s) { write(1, s, strlen(s)); write(1, "\n", 1); }

static void putnum(unsigned long v, int base, int width, int zero, int neg) {
    char b[24]; int i = 24;
    do { b[--i] = "0123456789abcdef"[v % base]; v /= base; } while (v && i > 1);
    if (neg) b[--i] = '-';
    while (24 - i < width && i > 0) b[--i] = zero ? '0' : ' ';
    write(1, b + i, 24 - i);
}
void printf(const char *f, ...) {
    va_list ap; va_start(ap, f);
    for (; *f; f++) {
        if (*f != '%') { write(1, f, 1); continue; }
        f++;
        int zero = 0, width = 0;
        if (*f == '0') { zero = 1; f++; }
        while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
        switch (*f) {
        case 's': { const char *s = va_arg(ap, const char *); if (!s) s = "(null)"; write(1, s, strlen(s)); break; }
        case 'd': { long v = va_arg(ap, int); putnum(v < 0 ? -v : v, 10, width, zero, v < 0); break; }
        case 'u': putnum(va_arg(ap, unsigned), 10, width, zero, 0); break;
        case 'x': putnum(va_arg(ap, unsigned long), 16, width, zero, 0); break;
        case 'c': { char c = (char)va_arg(ap, int); write(1, &c, 1); break; }
        case '%': write(1, "%", 1); break;
        default: write(1, f, 1);
        }
    }
    va_end(ap);
}
int readline(char *buf, int max) {
    long n = read(0, buf, max - 1);
    if (n <= 0) return -1;
    if (buf[n - 1] == '\n') n--;
    buf[n] = 0;
    return (int)n;
}
