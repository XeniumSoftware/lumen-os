#pragma once
/* Lumen system-call ABI (shared by the kernel and user programs).
 * int 0x80:  rax = number, args in rdi rsi rdx r10 r8 r9, result in rax (negative = error). */
#define SYS_EXIT     0   /* exit(code) */
#define SYS_WRITE    1   /* write(fd, buf, n) */
#define SYS_READ     2   /* read(fd, buf, n) */
#define SYS_GETPID   3
#define SYS_FORK     4   /* returns child pid in the parent, 0 in the child */
#define SYS_EXEC     5   /* exec(path, argv)  argv = NULL-terminated array */
#define SYS_WAIT     6   /* wait(pid or -1, int *status) -> pid of the reaped child */
#define SYS_SBRK     7   /* sbrk(incr) -> previous break */
#define SYS_OPEN     8   /* open(path, flags) -> fd */
#define SYS_CLOSE    9
#define SYS_SLEEP    10  /* sleep(milliseconds) */
#define SYS_YIELD    11
#define SYS_TICKS    12  /* timer ticks since boot (100 Hz) */
#define SYS_GETPPID  13
#define SYS_READDIR  14  /* readdir(path, index, struct dirent *) -> 1 ok, 0 end, <0 error */
#define SYS_CHDIR    15
#define SYS_GETCWD   16  /* getcwd(buf, size) */
#define SYS_KILL     17  /* kill(pid) */
#define SYS_PS       18  /* ps(struct psinfo *, max) -> count */
#define SYS_MEMINFO  19  /* meminfo(struct meminfo *) */
#define SYS_MKDIR    20
#define SYS_UNLINK   21

#define O_RDONLY 0
#define O_WRONLY 1
#define O_CREAT  0x40
#define O_TRUNC  0x200
#define O_APPEND 0x400

struct dirent  { char name[32]; int type; unsigned size; };       /* type: 1 file, 2 dir, 3 device */
struct psinfo  { int pid, ppid, state; char name[24]; };         /* state: 1 running/ready, 2 blocked, 3 zombie */
struct meminfo { unsigned long total_pages, free_pages; };       /* 4 KiB pages */
