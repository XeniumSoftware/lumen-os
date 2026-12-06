#pragma once
#include <stddef.h>
#include <stdint.h>
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
void *memmove(void *, const void *, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strstr(const char *, const char *);
/* heap */
void heap_init(void);
void *kmalloc(size_t n);
void kfree(void *p);
void heap_stats(size_t *used, size_t *total);
char *strcpy(char *, const char *);
char *strncpy_(char *dst, const char *src, size_t max);   /* copies at most max chars and always terminates */
void utoa_dec(unsigned long v, char *out);
uintptr_t heap_end(void);
