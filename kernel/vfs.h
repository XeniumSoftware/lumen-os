#pragma once
#include <stddef.h>
enum { VF = 1, VD = 2, VDEV = 3 };
enum { DEV_NULL, DEV_ZERO, DEV_TTY };
struct vnode {
    char name[32]; int type, dev;
    struct vnode *parent, *child, *next;
    char *data; size_t size, cap;
};
void vfs_init(void);
struct vnode *vfs_root(void);
struct vnode *vfs_lookup(struct vnode *cwd, const char *path);
struct vnode *vfs_create(struct vnode *cwd, const char *path, int type);
int  vfs_unlink(struct vnode *n);
int  vfs_write(struct vnode *n, const char *buf, size_t len, int append);
void vfs_path(struct vnode *n, char *out, size_t cap);
extern unsigned vfs_gen;
