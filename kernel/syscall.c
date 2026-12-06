#include "proc.h"
#include "vmm.h"
#include "lib.h"
#include "vfs.h"
#include "tty.h"
#include "shell.h"
#include "wm.h"
#include "input.h"
#include "pmm.h"

/* ---- user memory access: addresses are validated against the caller's page tables ---- */
static int ucopy_in(void *dst, uint64_t va, size_t n) {
    if (!vm_user_ok(cur->pml4, va, n, 0)) return -1;
    memcpy(dst, (const void *)(uintptr_t)va, n);
    return 0;
}
static int ucopy_out(uint64_t va, const void *src, size_t n) {
    if (!vm_user_ok(cur->pml4, va, n, 1)) return -1;
    memcpy((void *)(uintptr_t)va, src, n);
    return 0;
}
static int ustr(char *dst, uint64_t va, size_t max) {          /* NUL-terminated string, at most max-1 chars */
    for (size_t i = 0; i < max; i++) {
        if (ucopy_in(&dst[i], va + i, 1)) return -1;
        if (!dst[i]) return 0;
    }
    return -1;
}

static int strchr_(const char *s) { for (; *s; s++) if (*s == '/') return 1; return 0; }
static struct vnode *resolve(const char *p) { return vfs_lookup(cur->cwd ? cur->cwd : vfs_root(), p); }

static struct vnode *find_prog(const char *p) {
    struct vnode *v = resolve(p);
    if (!v && !strchr_(p)) { char b[64] = "/bin/"; if (strlen(p) < 50) { strcpy(b + 5, p); v = vfs_lookup(vfs_root(), b); } }
    return v;
}

static long sys_write(int fd, uint64_t buf, uint64_t n) {
    if (fd < 0 || fd >= MAXFD || !cur->fd[fd]) return -1;
    if (n > 65536) n = 65536;
    struct file *f = cur->fd[fd];
    if (!vm_user_ok(cur->pml4, buf, n, 0)) return -1;
    if (f->kind == FK_TTY) { term_putn((const char *)(uintptr_t)buf, n); wm_invalidate(); return (long)n; }
    if (f->kind == FK_VNODE && (f->flags & 3)) {
        if (f->vn->type == VDEV) { if (f->vn->dev == DEV_TTY) { term_putn((const char *)(uintptr_t)buf, n); wm_invalidate(); } return (long)n; }
        return vfs_write(f->vn, (const char *)(uintptr_t)buf, n, 1) ? -1 : (long)n;
    }
    return -1;
}
static long sys_read(int fd, uint64_t buf, uint64_t n) {
    if (fd < 0 || fd >= MAXFD || !cur->fd[fd]) return -1;
    if (n > 65536) n = 65536;
    struct file *f = cur->fd[fd];
    if (!vm_user_ok(cur->pml4, buf, n, 1)) return -1;
    if (f->kind == FK_TTY) {
        for (;;) {
            int r = tty_read((char *)(uintptr_t)buf, (int)(n > 1024 ? 1024 : n));
            if (r >= 0) return r;
            proc_block_tty();
        }
    }
    struct vnode *v = f->vn;
    if (v->type == VDEV) {
        if (v->dev == DEV_ZERO) { memset((void *)(uintptr_t)buf, 0, n); return (long)n; }
        return 0;
    }
    if (v->type != VF || f->off >= v->size) return 0;
    size_t k = v->size - f->off; if (k > n) k = n;
    memcpy((void *)(uintptr_t)buf, v->data + f->off, k);
    f->off += k;
    return (long)k;
}
static long sys_open(uint64_t path, int flags) {
    char p[128];
    if (ustr(p, path, sizeof p)) return -1;
    struct vnode *v = resolve(p);
    if (!v && (flags & O_CREAT)) v = vfs_create(cur->cwd ? cur->cwd : vfs_root(), p, VF);
    if (!v || v->type == VD) return -1;
    if ((flags & 3) && (flags & O_TRUNC) && v->type == VF) vfs_write(v, "", 0, 0);
    struct file *f = file_new(FK_VNODE, v, flags);
    if (!f) return -1;
    int fd = fd_alloc(f);
    if (fd < 0) file_put(f);
    return fd;
}
static long sys_exec(struct regs *r, uint64_t path, uint64_t uargv) {
    char p[128];
    if (ustr(p, path, sizeof p)) return -1;
    char *argv[17]; int argc = 0;
    char (*buf)[128] = kmalloc(16 * 128);
    if (!buf) return -1;
    long res = -1;
    while (uargv && argc < 16) {
        uint64_t ap;
        if (ucopy_in(&ap, uargv + (uint64_t)argc * 8, 8)) goto out;
        if (!ap) break;
        if (ustr(buf[argc], ap, 128)) goto out;
        argv[argc] = buf[argc]; argc++;
    }
    if (!argc) { strcpy(buf[0], p); argv[0] = buf[0]; argc = 1; }
    argv[argc] = 0;
    struct vnode *v = find_prog(p);
    res = proc_exec(r, v, argc, argv);
out:
    kfree(buf);
    return res;
}
static long sys_readdir(uint64_t path, int idx, uint64_t out) {
    char p[128];
    if (ustr(p, path, sizeof p)) return -1;
    struct vnode *d = resolve(p);
    if (!d || d->type != VD) return -1;
    struct vnode *k = d->child;
    for (int i = 0; k && i < idx; i++) k = k->next;
    if (!k) return 0;
    struct dirent e; memset(&e, 0, sizeof e);
    memcpy(e.name, k->name, sizeof e.name); e.type = k->type; e.size = (unsigned)k->size;
    return ucopy_out(out, &e, sizeof e) ? -1 : 1;
}

void syscall_dispatch(struct regs *r) {
    uint64_t a = r->rdi, b = r->rsi, c = r->rdx;
    long ret = -1;
    switch (r->rax) {
    case SYS_EXIT:   proc_exit((int)a);
    case SYS_WRITE:  ret = sys_write((int)a, b, c); break;
    case SYS_READ:   ret = sys_read((int)a, b, c); break;
    case SYS_GETPID: ret = cur->pid; break;
    case SYS_GETPPID: ret = cur->ppid; break;
    case SYS_FORK:   ret = proc_fork(r); break;
    case SYS_EXEC:   ret = sys_exec(r, a, b); break;
    case SYS_WAIT: {
        int st = 0, id = proc_wait((int)a, &st);
        if (id >= 0 && b && ucopy_out(b, &st, sizeof st)) id = -1;
        ret = id; break;
    }
    case SYS_SBRK: {
        int64_t inc = (int64_t)a; uint64_t old = cur->brk, nb = old + inc;
        if (nb < USER_BASE || nb > USER_TOP - (2ull << 20)) { ret = -1; break; }
        for (uint64_t p = (old + PAGE - 1) & ~(PAGE - 1); p < nb; p += PAGE) if (vm_alloc(cur->pml4, p, PTE_W | PTE_U)) { ret = -1; goto done; }
        cur->brk = nb; ret = (long)old; break;
    }
    case SYS_OPEN:   ret = sys_open(a, (int)b); break;
    case SYS_CLOSE:
        if (a < MAXFD && cur->fd[a]) { file_put(cur->fd[a]); cur->fd[a] = 0; ret = 0; }
        break;
    case SYS_SLEEP:  ret = proc_sleep((unsigned)a); break;
    case SYS_YIELD:  schedule(); ret = 0; break;
    case SYS_TICKS:  ret = (long)timer_ticks(); break;
    case SYS_READDIR: ret = sys_readdir(a, (int)b, c); break;
    case SYS_CHDIR: {
        char p[128];
        if (ustr(p, a, sizeof p)) break;
        struct vnode *d = resolve(p);
        if (d && d->type == VD) { cur->cwd = d; ret = 0; }
        break;
    }
    case SYS_GETCWD: {
        char p[128]; vfs_path(cur->cwd ? cur->cwd : vfs_root(), p, sizeof p);
        size_t l = strlen(p) + 1;
        if (l <= b && !ucopy_out(a, p, l)) ret = (long)l;
        break;
    }
    case SYS_KILL:   ret = proc_kill((int)a); break;
    case SYS_PS: {
        struct psinfo tmp[MAXPROC]; int n;
        proc_list(tmp, MAXPROC, &n);
        if (n > (int)b) n = (int)b;
        if (!ucopy_out(a, tmp, (size_t)n * sizeof tmp[0])) ret = n;
        break;
    }
    case SYS_MEMINFO: {
        struct meminfo m = { pmm_total_pages(), pmm_free_pages() };
        if (!ucopy_out(a, &m, sizeof m)) ret = 0;
        break;
    }
    case SYS_MKDIR: {
        char p[128];
        if (ustr(p, a, sizeof p)) break;
        if (vfs_create(cur->cwd ? cur->cwd : vfs_root(), p, VD)) ret = 0;
        break;
    }
    case SYS_UNLINK: {
        char p[128];
        if (ustr(p, a, sizeof p)) break;
        struct vnode *v = resolve(p);
        if (v && v != cur->cwd && !vfs_unlink(v)) ret = 0;
        break;
    }
    default: ret = -1;
    }
done:
    r->rax = (uint64_t)ret;
}
