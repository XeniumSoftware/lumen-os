#include "shell.h"
#include "lib.h"
#include "vfs.h"
#include "gfx.h"
#include "input.h"

#ifdef __x86_64__
#define ARCHUN "x86_64"
#else
#define ARCHUN "i686"
#endif

/* ================= terminal buffer =================
 * Lines hold printable text plus inline control bytes:
 *   0x01..0x07 colour (7 = default)   0x0E jump to info column   0x10 logo here   0x11 colour swatches */
#define COLS 64
#define LN 112
#define TL 256
static char tl[TL][LN];
static int th, tcol, tvis, tcount = 1;

static void newline(void) { th = (th + 1) % TL; tl[th][0] = 0; tcol = 0; tvis = 0; if (tcount < TL) tcount++; }
static void store(char c) { if (tcol < LN - 1) { tl[th][tcol++] = c; tl[th][tcol] = 0; } }
static void raw(char c) { if (tvis >= COLS) newline(); store(c); tvis++; }
static void term_putc(char c) {
    if (c == '\n') newline();
    else if (c == '\t') { do raw(' '); while (tvis & 3); }
    else if ((c >= 1 && c <= 7) || c == 0x0E || c == 0x10 || c == 0x11) { store(c); if (c >= 0x0E) tvis += 22; }
    else if (c >= 32 && c < 127) raw(c);
}
void term_putn(const char *s, size_t n) { for (size_t i = 0; i < n; i++) term_putc(s[i]); }
static void term_puts(const char *s) { term_putn(s, strlen(s)); }
static void term_clear(void) { th = 0; tcol = 0; tvis = 0; tcount = 1; tl[0][0] = 0; }

/* ================= shell ================= */
static struct vnode *cwd;
static char inbuf[100]; static int inlen;

/* output of the running command is captured, then routed (terminal / file / next pipe stage) */
static char *ob; static size_t olen, ocap;
static void outn(const char *s, size_t n) {
    if (olen + n + 1 > ocap) {
        size_t nc = (olen + n + 1) * 2 + 64;
        char *d = kmalloc(nc);
        if (!d) return;
        if (ob) { memcpy(d, ob, olen); kfree(ob); }
        ob = d; ocap = nc;
    }
    memcpy(ob + olen, s, n); olen += n; ob[olen] = 0;
}
static void out(const char *s) { outn(s, strlen(s)); }
static void outnum(unsigned long v) {
    char b[24]; int i = 23; b[i] = 0;
    do { b[--i] = '0' + v % 10; v /= 10; } while (v);
    out(b + i);
}
static void err(const char *cmd, const char *msg, const char *arg) {
    out(cmd); out(": "); if (arg) { out(arg); out(": "); } out(msg); out("\n");
}

typedef void (*cmdfn)(int, char **, const char *, size_t);

static void c_help(int c, char **v, const char *in, size_t n);
static void c_neofetch(int c, char **v, const char *in, size_t n);
static void c_ls(int c, char **v, const char *in, size_t n) {
    (void)in; (void)n;
    int lng = 0; const char *path = 0;
    for (int i = 1; i < c; i++) { if (!strcmp(v[i], "-l")) lng = 1; else path = v[i]; }
    struct vnode *d = path ? vfs_lookup(cwd, path) : cwd;
    if (!d) { err("ls", "no such file or directory", path); return; }
    if (d->type != VD) { out(d->name); out("\n"); return; }
    for (struct vnode *k = d->child; k; k = k->next) {
        if (lng) { out(k->type == VD ? "d " : k->type == VDEV ? "c " : "- "); outnum(k->size); out("\t"); }
        out(k->name); if (k->type == VD) out("/");
        out(lng ? "\n" : "  ");
    }
    if (!lng) out("\n");
}
static void c_cd(int c, char **v, const char *in, size_t n) {
    (void)in; (void)n;
    struct vnode *d = c > 1 ? vfs_lookup(cwd, v[1]) : vfs_lookup(cwd, "/home/user");
    if (!d) err("cd", "no such directory", c > 1 ? v[1] : 0);
    else if (d->type != VD) err("cd", "not a directory", v[1]);
    else cwd = d;
}
static void c_pwd(int c, char **v, const char *in, size_t n) {
    (void)c; (void)v; (void)in; (void)n;
    char b[128]; vfs_path(cwd, b, sizeof b); out(b); out("\n");
}
static void c_cat(int c, char **v, const char *in, size_t n) {
    if (c < 2) { if (in) outn(in, n); return; }
    for (int i = 1; i < c; i++) {
        struct vnode *f = vfs_lookup(cwd, v[i]);
        if (!f) err("cat", "no such file", v[i]);
        else if (f->type == VD) err("cat", "is a directory", v[i]);
        else if (f->type == VF && f->size) outn(f->data, f->size);
    }
}
static void c_echo(int c, char **v, const char *in, size_t n) {
    (void)in; (void)n;
    for (int i = 1; i < c; i++) { if (i > 1) out(" "); out(v[i]); }
    out("\n");
}
static void c_mkdir(int c, char **v, const char *in, size_t n) {
    (void)in; (void)n;
    for (int i = 1; i < c; i++) if (!vfs_create(cwd, v[i], VD)) err("mkdir", "cannot create directory", v[i]);
}
static void c_touch(int c, char **v, const char *in, size_t n) {
    (void)in; (void)n;
    for (int i = 1; i < c; i++) if (!vfs_lookup(cwd, v[i]) && !vfs_create(cwd, v[i], VF)) err("touch", "cannot create", v[i]);
}
static void c_rm(int c, char **v, const char *in, size_t n) {
    (void)in; (void)n;
    for (int i = 1; i < c; i++) {
        struct vnode *f = vfs_lookup(cwd, v[i]);
        if (!f) { err("rm", "no such file", v[i]); continue; }
        if (f == cwd) { err("rm", "cannot remove current directory", v[i]); continue; }
        int r = vfs_unlink(f);
        if (r == -2) err("rm", "directory not empty", v[i]);
        else if (r) err("rm", "cannot remove", v[i]);
    }
}
static int copy_file(const char *cmd, const char *src, const char *dst) {
    struct vnode *s = vfs_lookup(cwd, src);
    if (!s || s->type != VF) { err(cmd, "no such file", src); return -1; }
    struct vnode *d = vfs_lookup(cwd, dst);
    if (d && d->type == VD) {            /* copy into directory */
        char p[160]; size_t l = strlen(dst);
        if (l + strlen(s->name) + 2 > sizeof p) return -1;
        memcpy(p, dst, l); if (l && p[l - 1] != '/') p[l++] = '/';
        memcpy(p + l, s->name, strlen(s->name) + 1);
        d = vfs_lookup(cwd, p); if (!d) d = vfs_create(cwd, p, VF);
    } else if (!d) d = vfs_create(cwd, dst, VF);
    if (!d || d == s) { err(cmd, "cannot write", dst); return -1; }
    return vfs_write(d, s->data, s->size, 0);
}
static void c_cp(int c, char **v, const char *in, size_t n) { (void)in; (void)n; if (c != 3) out("usage: cp src dst\n"); else copy_file("cp", v[1], v[2]); }
static void c_mv(int c, char **v, const char *in, size_t n) {
    (void)in; (void)n;
    if (c != 3) { out("usage: mv src dst\n"); return; }
    if (!copy_file("mv", v[1], v[2])) vfs_unlink(vfs_lookup(cwd, v[1]));
}
static void c_clear(int c, char **v, const char *in, size_t n) { (void)c; (void)v; (void)in; (void)n; term_clear(); }
static void c_uname(int c, char **v, const char *in, size_t n) {
    (void)in; (void)n;
    if (c > 1 && !strcmp(v[1], "-m")) out(ARCHUN "\n");
    else if (c > 1 && !strcmp(v[1], "-a")) out("Lumen 0.4 lumen " ARCHUN "\n");
    else out("Lumen\n");
}
static void c_whoami(int c, char **v, const char *in, size_t n) { (void)c; (void)v; (void)in; (void)n; out("user\n"); }
static void c_mem(int c, char **v, const char *in, size_t n) {
    (void)c; (void)v; (void)in; (void)n;
    size_t u, t; heap_stats(&u, &t);
    out("heap: "); outnum(u / 1024); out(" KB used, "); outnum((t - u) / 1024); out(" KB free\n");
}
static void c_uptime(int c, char **v, const char *in, size_t n) {
    (void)c; (void)v; (void)in; (void)n;
    unsigned long s = timer_ticks() / 100;
    out("up "); outnum(s / 60); out(" min "); outnum(s % 60); out(" s\n");
}
static void c_reboot(int c, char **v, const char *in, size_t n) {
    (void)c; (void)v; (void)in; (void)n;
    asm volatile("outb %0,%1" :: "a"((unsigned char)0xFE), "Nd"((unsigned short)0x64));
}
/* line iterator over stdin or files */
static void each_line(const char *text, size_t n, const char *pat, int mode, unsigned long *cnt) {
    size_t i = 0;
    while (i < n) {
        size_t j = i; while (j < n && text[j] != '\n') j++;
        char tmp[256]; size_t l = j - i; if (l > 255) l = 255;
        memcpy(tmp, text + i, l); tmp[l] = 0;
        if (mode == 0) { if (strstr(tmp, pat)) { outn(text + i, j - i); out("\n"); } }
        else { cnt[0]++; int in = 0; for (size_t k = 0; k < l; k++) { if (tmp[k] != ' ' && tmp[k] != '\t') { if (!in) cnt[1]++; in = 1; } else in = 0; } }
        i = j + 1;
    }
}
static void c_grep(int c, char **v, const char *in, size_t n) {
    if (c < 2) { out("usage: grep pattern [file...]\n"); return; }
    if (c == 2) { if (in) each_line(in, n, v[1], 0, 0); return; }
    for (int i = 2; i < c; i++) {
        struct vnode *f = vfs_lookup(cwd, v[i]);
        if (!f || f->type != VF) err("grep", "no such file", v[i]); else if (f->size) each_line(f->data, f->size, v[1], 0, 0);
    }
}
static void c_wc(int c, char **v, const char *in, size_t n) {
    unsigned long cnt[2] = { 0, 0 }; size_t bytes = 0;
    if (c < 2) { if (in) { each_line(in, n, 0, 1, cnt); bytes = n; } }
    else {
        struct vnode *f = vfs_lookup(cwd, v[1]);
        if (!f || f->type != VF) { err("wc", "no such file", v[1]); return; }
        if (f->size) each_line(f->data, f->size, 0, 1, cnt);
        bytes = f->size;
    }
    outnum(cnt[0]); out(" "); outnum(cnt[1]); out(" "); outnum(bytes); out("\n");
}
static void c_head(int c, char **v, const char *in, size_t n) {
    int lines = 10, a = 1; const char *text = in; size_t len = n;
    if (c > 2 && !strcmp(v[1], "-n")) { lines = 0; for (const char *p = v[2]; *p >= '0' && *p <= '9'; p++) lines = lines * 10 + (*p - '0'); a = 3; }
    if (c > a) {
        struct vnode *f = vfs_lookup(cwd, v[a]);
        if (!f || f->type != VF) { err("head", "no such file", v[a]); return; }
        text = f->data; len = f->size;
    }
    if (!text) return;
    size_t i = 0;
    while (i < len && lines > 0) { size_t j = i; while (j < len && text[j] != '\n') j++; outn(text + i, j - i); out("\n"); i = j + 1; lines--; }
}

static const struct { const char *name; cmdfn fn; const char *help; } cmds[] = {
    { "help", c_help, "show this list" }, { "ls", c_ls, "list files (-l)" }, { "cd", c_cd, "change directory" },
    { "pwd", c_pwd, "print directory" }, { "cat", c_cat, "print files / stdin" }, { "echo", c_echo, "print text" },
    { "mkdir", c_mkdir, "make directory" }, { "touch", c_touch, "create empty file" }, { "rm", c_rm, "remove file/empty dir" },
    { "cp", c_cp, "copy file" }, { "mv", c_mv, "move file" }, { "grep", c_grep, "filter lines" },
    { "wc", c_wc, "lines words bytes" }, { "head", c_head, "first lines (-n N)" }, { "clear", c_clear, "clear screen" },
    { "uname", c_uname, "system info (-a, -m)" }, { "whoami", c_whoami, "current user" }, { "mem", c_mem, "heap usage" },
    { "uptime", c_uptime, "time since boot" }, { "neofetch", c_neofetch, "system information" }, { "reboot", c_reboot, "restart" },
};
#define NCMD ((int)(sizeof cmds / sizeof cmds[0]))
static void cpu_brand(char *o, size_t cap) {
    unsigned a, b, c, d, r[12];
    asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000000u), "c"(0));
    if (a < 0x80000004u) { memcpy(o, "unknown", 8); return; }
    for (int i = 0; i < 3; i++) {
        asm volatile("cpuid" : "=a"(r[i * 4]), "=b"(r[i * 4 + 1]), "=c"(r[i * 4 + 2]), "=d"(r[i * 4 + 3]) : "a"(0x80000002u + i), "c"(0));
    }
    char t[49]; memcpy(t, r, 48); t[48] = 0;
    const char *p = t; while (*p == ' ') p++;
    size_t l = strlen(p); if (l > cap - 1) l = cap - 1;
    memcpy(o, p, l); o[l] = 0;
}
static void kv(const char *k, const char *v) { out("\x0E"); out("\x02"); out(k); out("\x07"); out(": "); out(v); out("\n"); }
static void c_neofetch(int c, char **v, const char *in, size_t n) {
    (void)c; (void)v; (void)in; (void)n;
    char b[64]; size_t u, t; heap_stats(&u, &t);
    out("\x10\x0E\x03" "user" "\x07" "@" "\x03" "lumen\n");
    out("\x0E\x05" "-----------\n");
    kv("OS", "Lumen OS 0.4 " ARCHUN);
    kv("Kernel", "lumen " ARCHUN);
    unsigned long sec = timer_ticks() / 100;
    char *p = b; unsigned long m = sec / 60, sc = sec % 60; char tmp[12]; int i;
    i = 0; do { tmp[i++] = '0' + m % 10; m /= 10; } while (m); while (i) *p++ = tmp[--i];
    memcpy(p, " min ", 5); p += 5;
    i = 0; do { tmp[i++] = '0' + sc % 10; sc /= 10; } while (sc); while (i) *p++ = tmp[--i];
    memcpy(p, " s", 3); kv("Uptime", b);
    kv("Shell", "lsh");
    p = b; unsigned long w = gfx_w(), h = gfx_h();
    i = 0; do { tmp[i++] = '0' + w % 10; w /= 10; } while (w); while (i) *p++ = tmp[--i];
    *p++ = 'x';
    i = 0; do { tmp[i++] = '0' + h % 10; h /= 10; } while (h); while (i) *p++ = tmp[--i];
    *p = 0; kv("Resolution", b);
    kv("Terminal", "Lumen Terminal");
    char cpu[40]; cpu_brand(cpu, sizeof cpu); kv("CPU", cpu);
    p = b; unsigned long uk = u / 1024, tm = t / (1024 * 1024);
    i = 0; do { tmp[i++] = '0' + uk % 10; uk /= 10; } while (uk); while (i) *p++ = tmp[--i];
    memcpy(p, " KB / ", 6); p += 6;
    i = 0; do { tmp[i++] = '0' + tm % 10; tm /= 10; } while (tm); while (i) *p++ = tmp[--i];
    memcpy(p, " MB heap", 9); kv("Memory", b);
    out("\x11\n");
}
static void c_help(int c, char **v, const char *in, size_t n) {
    (void)c; (void)v; (void)in; (void)n;
    for (int i = 0; i < NCMD; i++) { out(cmds[i].name); out("\t- "); out(cmds[i].help); out("\n"); }
    out("Use  >  >>  and  |  for redirection and pipes.\n");
}

/* ---- parsing: stages split on '|', tokens split on spaces, "quotes" and > / >> redirects ---- */
#define MAXARG 16
static void run_line(char *line) {
    char *stage[8]; int ns = 0, q = 0;
    stage[ns++] = line;
    for (char *p = line; *p; p++) {
        if (*p == '"') q = !q;
        else if (*p == '|' && !q && ns < 8) { *p = 0; stage[ns++] = p + 1; }
    }
    char *in = 0; size_t inlen = 0; int last_redir = 0;
    for (int s = 0; s < ns; s++) {
        char *argv[MAXARG]; int argc = 0; char *rfile = 0; int append = 0;
        char *p = stage[s];
        for (;;) {
            while (*p == ' ') p++;
            if (!*p) break;
            char *tok;
            if (*p == '"') { tok = ++p; while (*p && *p != '"') p++; if (*p) *p++ = 0; }
            else { tok = p; while (*p && *p != ' ') p++; if (*p) *p++ = 0; }
            if (tok[0] == '>') {
                append = tok[1] == '>'; rfile = tok + (append ? 2 : 1);
                if (!*rfile) {
                    while (*p == ' ') p++;
                    rfile = p; while (*p && *p != ' ') p++; if (*p) *p++ = 0;
                }
            } else if (argc < MAXARG) argv[argc++] = tok;
        }
        ob = 0; olen = ocap = 0;
        if (argc) {
            int f = 0;
            for (int i = 0; i < NCMD; i++) if (!strcmp(argv[0], cmds[i].name)) { cmds[i].fn(argc, argv, in, inlen); f = 1; break; }
            if (!f) err(argv[0], "command not found", 0);
        }
        kfree(in);
        last_redir = 0; in = 0; inlen = 0;
        if (rfile && *rfile) {
            struct vnode *f = vfs_lookup(cwd, rfile);
            if (!f) f = vfs_create(cwd, rfile, VF);
            if (!f) { out("sh: cannot open "); out(rfile); out("\n"); term_putn(ob, olen); }
            else vfs_write(f, ob ? ob : "", olen, append);
            kfree(ob); ob = 0; last_redir = 1;
        } else { in = ob; inlen = olen; }
    }
    if (!last_redir && in) term_putn(in, inlen);
    kfree(in);
    if (tcol > 0) newline();
}

static void prompt_str(char *b, size_t cap) {
    char p[96]; vfs_path(cwd, p, sizeof p);
    size_t o = 0; const char *h = "lumen:";
    while (*h && o + 1 < cap) b[o++] = *h++;
    for (char *s = p; *s && o + 1 < cap; s++) b[o++] = *s;
    if (o + 3 < cap) { b[o++] = '%'; b[o++] = ' '; }
    b[o] = 0;
}

void shell_init(void) {
    vfs_init();
    cwd = vfs_lookup(vfs_root(), "/home/user");
    struct vnode *m = vfs_lookup(vfs_root(), "/etc/motd");
    term_clear();
    if (m && m->size) term_putn(m->data, m->size);
}

void term_key(char c) {
    if (c == '\n') {
        char pr[128]; prompt_str(pr, sizeof pr);
        term_puts(pr); term_putn(inbuf, inlen); newline();
        inbuf[inlen] = 0; inlen = 0;
        char line[100]; memcpy(line, inbuf, sizeof line);
        run_line(line);
    } else if (c == '\b') { if (inlen > 0) inlen--; }
    else if (c >= 32 && c < 127 && inlen < (int)sizeof inbuf - 1) inbuf[inlen++] = c;
}

static const uint32_t pal[8] = { 0, RGB(90, 255, 120), RGB(120, 190, 255), RGB(190, 140, 255),
                                 RGB(255, 210, 90), RGB(130, 134, 146), RGB(255, 100, 100), RGB(225, 225, 230) };
#define INFOX 150
static void draw_line(int ox, int ly, const char *s) {
    char seg[LN]; int sn = 0, px = 0; uint32_t col = pal[7];
    for (int i = 0;; i++) {
        char c = s[i];
        if (c == 0 || (c >= 1 && c <= 7) || c == 0x0E || c == 0x10 || c == 0x11) {
            if (sn) { seg[sn] = 0; gfx_text(FONT_REGULAR, ox + px, ly, seg, col, 255); px += gfx_text_w(FONT_REGULAR, seg); sn = 0; }
            if (!c) break;
            if (c <= 7) col = pal[c];
            else if (c == 0x0E) px = INFOX;
            else if (c == 0x10) {                       /* logo: gradient squircle with a ring */
                gfx_rrect_vgrad(ox, ly, 120, 120, 28, RGB(176, 120, 255), RGB(60, 90, 230), 255);
                gfx_circle(ox + 60, ly + 60, 32, 0xFFFFFF, 235);
                gfx_circle(ox + 60, ly + 60, 24, RGB(112, 100, 240), 255);
                gfx_circle(ox + 60, ly + 60, 10, 0xFFFFFF, 255);
            } else {                                    /* swatches */
                static const uint32_t sw[8] = { RGB(70, 70, 76), RGB(255, 100, 100), RGB(90, 255, 120), RGB(255, 210, 90),
                                                RGB(120, 190, 255), RGB(190, 140, 255), RGB(110, 230, 230), RGB(235, 235, 240) };
                for (int k = 0; k < 8; k++) gfx_rrect(ox + INFOX + k * 26, ly + 2, 22, 14, 3, sw[k], 255);
            }
        } else seg[sn++] = c;
    }
}

void term_draw(int x, int y, int w, int h, int maxed) {
    gfx_rrect_ex(x, y + 30, w, h - 30, maxed ? 0 : 10, RGB(30, 30, 34), RGB(18, 18, 22), 255, 12);
    int rows = (h - 30 - 16) / 20;
    if (rows < 2) return;
    int n = rows - 1, avail = tcount - 1;
    for (int k = 0; k < n; k++) {
        if (n - k > avail) continue;
        int idx = ((th - (n - k)) % TL + TL) % TL;
        draw_line(x + 16, y + 40 + k * 20, tl[idx]);
    }
    char pr[128], ln[200]; prompt_str(pr, sizeof pr);
    int py = y + 40 + n * 20, px = x + 16;
    gfx_text(FONT_REGULAR, px, py, pr, RGB(90, 255, 120), 255);
    px += gfx_text_w(FONT_REGULAR, pr);
    memcpy(ln, inbuf, inlen); ln[inlen] = '_'; ln[inlen + 1] = 0;
    gfx_text(FONT_REGULAR, px, py, ln, RGB(255, 255, 255), 255);
}
