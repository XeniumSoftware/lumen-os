#pragma once
/* Minimal user-space runtime for Lumen programs: syscall wrappers + a few libc-like helpers. */
#include <stddef.h>
#include <stdint.h>
#include "abi.h"

static inline long sc(long n, long a, long b, long c, long d) {
    long r; register long r10 __asm__("r10") = d;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10) : "memory");
    return r;
}
static inline void exit(int c) { sc(SYS_EXIT, c, 0, 0, 0); for (;;) ; }
static inline long write(int fd, const void *b, size_t n) { return sc(SYS_WRITE, fd, (long)b, n, 0); }
static inline long read(int fd, void *b, size_t n) { return sc(SYS_READ, fd, (long)b, n, 0); }
static inline int getpid(void) { return (int)sc(SYS_GETPID, 0, 0, 0, 0); }
static inline int getppid(void) { return (int)sc(SYS_GETPPID, 0, 0, 0, 0); }
static inline int fork(void) { return (int)sc(SYS_FORK, 0, 0, 0, 0); }
static inline int exec(const char *p, char **argv) { return (int)sc(SYS_EXEC, (long)p, (long)argv, 0, 0); }
static inline int wait(int pid, int *st) { return (int)sc(SYS_WAIT, pid, (long)st, 0, 0); }
static inline void *sbrk(long n) { return (void *)sc(SYS_SBRK, n, 0, 0, 0); }
static inline int open(const char *p, int fl) { return (int)sc(SYS_OPEN, (long)p, fl, 0, 0); }
static inline int close(int fd) { return (int)sc(SYS_CLOSE, fd, 0, 0, 0); }
static inline void msleep(unsigned ms) { sc(SYS_SLEEP, ms, 0, 0, 0); }
static inline void yield(void) { sc(SYS_YIELD, 0, 0, 0, 0); }
static inline unsigned long ticks(void) { return (unsigned long)sc(SYS_TICKS, 0, 0, 0, 0); }
static inline int readdir(const char *p, int i, struct dirent *e) { return (int)sc(SYS_READDIR, (long)p, i, (long)e, 0); }
static inline int chdir(const char *p) { return (int)sc(SYS_CHDIR, (long)p, 0, 0, 0); }
static inline int getcwd(char *b, size_t n) { return (int)sc(SYS_GETCWD, (long)b, n, 0, 0); }
static inline int kill(int pid) { return (int)sc(SYS_KILL, pid, 0, 0, 0); }
static inline int ps(struct psinfo *p, int max) { return (int)sc(SYS_PS, (long)p, max, 0, 0); }
static inline int meminfo(struct meminfo *m) { return (int)sc(SYS_MEMINFO, (long)m, 0, 0, 0); }
static inline int mkdir(const char *p) { return (int)sc(SYS_MKDIR, (long)p, 0, 0, 0); }
static inline int unlink(const char *p) { return (int)sc(SYS_UNLINK, (long)p, 0, 0, 0); }

void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
void *memmove(void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
void puts(const char *s);                  /* writes s and a newline to stdout */
void printf(const char *fmt, ...);         /* %s %d %u %x %c %% with optional width/0 flag */
int readline(char *buf, int max);          /* reads one line from stdin (without the newline); -1 on EOF */
