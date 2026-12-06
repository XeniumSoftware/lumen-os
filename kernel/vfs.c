#include "vfs.h"
#ifdef __x86_64__
struct userbin { const char *name; const unsigned char *data; unsigned len; };
extern const struct userbin userbins[];
extern const int nuserbins;
#endif
#include "lib.h"
#include "shell.h"

static struct vnode *root;
unsigned vfs_gen;                       /* bumped on every change; the persistence layer watches it */
struct vnode *vfs_root(void) { return root; }

static struct vnode *mk(const char *name, int type, struct vnode *parent) {
    struct vnode *v = kmalloc(sizeof *v);
    if (!v) return 0;
    memset(v, 0, sizeof *v);
    size_t l = strlen(name); if (l > 31) l = 31;
    memcpy(v->name, name, l);
    v->type = type; v->parent = parent;
    if (parent) {
        if (!parent->child) parent->child = v;
        else { struct vnode *t = parent->child; while (t->next) t = t->next; t->next = v; }
    }
    return v;
}
static struct vnode *find(struct vnode *d, const char *name) {
    for (struct vnode *c = d->child; c; c = c->next) if (!strcmp(c->name, name)) return c;
    return 0;
}
struct vnode *vfs_lookup(struct vnode *cwd, const char *p) {
    struct vnode *n = (p[0] == '/') ? root : cwd;
    char comp[32];
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        size_t l = 0;
        while (p[l] && p[l] != '/') l++;
        if (l >= 32) return 0;
        memcpy(comp, p, l); comp[l] = 0; p += l;
        if (!strcmp(comp, ".")) continue;
        if (n->type != VD) return 0;
        if (!strcmp(comp, "..")) { if (n->parent) n = n->parent; continue; }
        n = find(n, comp);
        if (!n) return 0;
    }
    return n;
}
struct vnode *vfs_create(struct vnode *cwd, const char *path, int type) {
    size_t l = strlen(path);
    while (l > 1 && path[l - 1] == '/') l--;
    size_t s = l;
    while (s > 0 && path[s - 1] != '/') s--;
    char dir[128], name[32];
    if (l - s == 0 || l - s >= 32 || s >= sizeof dir) return 0;
    memcpy(name, path + s, l - s); name[l - s] = 0;
    if (!strcmp(name, ".") || !strcmp(name, "..")) return 0;
    struct vnode *par;
    if (s == 0) par = cwd;
    else { memcpy(dir, path, s); dir[s] = 0; par = vfs_lookup(cwd, dir); }
    if (!par || par->type != VD || find(par, name)) return 0;
    vfs_gen++;
    return mk(name, type, par);
}
int vfs_unlink(struct vnode *n) {
    if (n == root) return -1;
    if (n->type == VD && n->child) return -2;
    struct vnode *p = n->parent;
    if (p->child == n) p->child = n->next;
    else { struct vnode *t = p->child; while (t->next != n) t = t->next; t->next = n->next; }
    kfree(n->data); kfree(n);
    vfs_gen++;
    return 0;
}
int vfs_write(struct vnode *n, const char *buf, size_t len, int append) {
    if (n->type == VDEV) { if (n->dev == DEV_TTY) term_putn(buf, len); return 0; }
    if (n->type != VF) return -1;
    if (!append) n->size = 0;
    if (n->size + len + 1 > n->cap) {
        size_t nc = (n->size + len + 1) * 2;
        char *d = kmalloc(nc);
        if (!d) return -1;
        if (n->data) { memcpy(d, n->data, n->size); kfree(n->data); }
        n->data = d; n->cap = nc;
    }
    memcpy(n->data + n->size, buf, len); n->size += len; n->data[n->size] = 0;
    vfs_gen++;
    return 0;
}
void vfs_path(struct vnode *n, char *out, size_t cap) {
    const char *parts[16]; int k = 0;
    for (; n && n != root && k < 16; n = n->parent) parts[k++] = n->name;
    size_t o = 0;
    if (!k) { out[0] = '/'; out[1] = 0; return; }
    while (k--) {
        if (o + 1 < cap) out[o++] = '/';
        for (const char *s = parts[k]; *s && o + 1 < cap; s++) out[o++] = *s;
    }
    out[o] = 0;
}
static void put(const char *path, const char *text) {
    struct vnode *f = vfs_create(root, path, VF);
    if (f) vfs_write(f, text, strlen(text), 0);
}
void vfs_init(void) {
    root = mk("", VD, 0);
    vfs_create(root, "/bin", VD); vfs_create(root, "/dev", VD); vfs_create(root, "/etc", VD);
    vfs_create(root, "/home", VD); vfs_create(root, "/home/user", VD); vfs_create(root, "/tmp", VD);
    struct vnode *d;
    if ((d = vfs_create(root, "/dev/null", VDEV))) d->dev = DEV_NULL;
    if ((d = vfs_create(root, "/dev/zero", VDEV))) d->dev = DEV_ZERO;
    if ((d = vfs_create(root, "/dev/tty", VDEV)))  d->dev = DEV_TTY;
    vfs_create(root, "/home/user/site", VD);
    put("/home/user/site/index.html", "<h1>Demo site</h1><p>A page served from the Lumen RAM filesystem.</p>"
        "<ul><li><a href=\"page2.html\">Second page</a></li><li><a href=\"/home/user/readme.txt\">readme.txt (plain text)</a></li>"
        "<li><a href=\"xenium://home\">Xenium start page</a></li></ul>"
        "<p>Edit this file from the shell: echo \"&lt;h1&gt;Hi&lt;/h1&gt;\" &gt; /home/user/site/new.html</p>");
    put("/home/user/site/page2.html", "<h1>Page two</h1><p>Relative links work.</p><p><a href=\"index.html\">Back to the demo site</a></p>");
#ifdef __x86_64__
    for (int i = 0; i < nuserbins; i++) {                       /* programs built from user/ */
        char path[48] = "/bin/";
        strcpy(path + 5, userbins[i].name);
        struct vnode *f = vfs_create(root, path, VF);
        if (f) vfs_write(f, (const char *)userbins[i].data, userbins[i].len, 0);
    }
#endif
    put("/etc/hostname", "lumen\n");
    put("/etc/motd", "Welcome to Lumen OS.\nType 'help' for a list of commands.\n");
    put("/home/user/readme.txt", "Lumen OS\nA small Unix-like system written from scratch.\nTry: ls, cat, echo hi > file, grep, wc, mem\n");
}
