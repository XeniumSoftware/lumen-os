#include "pfs.h"
#include "vfs.h"
#include "ata.h"
#include "lib.h"
#include "input.h"

#define FS_LBA   2048u
#define MAXSLOT  8192u                  /* sectors per slot: 4 MiB snapshots */
#define MINSLOT  256u
static const char MAGIC[8] = { 'L', 'U', 'M', 'E', 'N', 'F', 'S', '1' };
struct hdr { char magic[8]; uint32_t seq, bytes, crc, nodes; };

static int disk = -1, mounted, active = -1;
static uint32_t slot_sectors, seq, saved_gen, seen_gen;
static unsigned long changed_at;
static const char *status = "no disk";

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); }
    return ~c;
}

/* ---- serialise: preorder; entry = type, depth, namelen(2), size(4), name, data. /dev is never stored. ---- */
static size_t ser_size(struct vnode *n, int depth, uint32_t *cnt) {
    size_t t = 0;
    for (struct vnode *c = n->child; c; c = c->next) {
        if (c->type == VDEV || (depth == 0 && !strcmp(c->name, "dev"))) continue;
        t += 8 + strlen(c->name) + (c->type == VF ? c->size : 0); (*cnt)++;
        if (c->type == VD) t += ser_size(c, depth + 1, cnt);
    }
    return t;
}
static uint8_t *ser_write(struct vnode *n, int depth, uint8_t *p) {
    for (struct vnode *c = n->child; c; c = c->next) {
        if (c->type == VDEV || (depth == 0 && !strcmp(c->name, "dev"))) continue;
        uint16_t nl = (uint16_t)strlen(c->name); uint32_t sz = c->type == VF ? (uint32_t)c->size : 0;
        p[0] = (uint8_t)c->type; p[1] = (uint8_t)depth; memcpy(p + 2, &nl, 2); memcpy(p + 4, &sz, 4); p += 8;
        memcpy(p, c->name, nl); p += nl;
        if (sz) { memcpy(p, c->data, sz); p += sz; }
        if (c->type == VD) p = ser_write(c, depth + 1, p);
    }
    return p;
}
static void wipe(struct vnode *n) {
    struct vnode *c = n->child;
    while (c) { struct vnode *nx = c->next; if (c->type != VDEV) { wipe(c); vfs_unlink(c); } c = nx; }
}
static int deser(const uint8_t *p, uint32_t bytes, uint32_t nodes) {
    struct vnode *stack[33]; stack[0] = vfs_root();
    const uint8_t *e = p + bytes;
    for (uint32_t i = 0; i < nodes; i++) {
        if (p + 8 > e) return -1;
        int type = p[0], depth = p[1]; uint16_t nl; uint32_t sz; memcpy(&nl, p + 2, 2); memcpy(&sz, p + 4, 4); p += 8;
        if (depth > 31 || nl == 0 || nl > 31 || p + nl + sz > e) return -1;
        char name[32]; memcpy(name, p, nl); name[nl] = 0; p += nl;
        struct vnode *par = stack[depth];
        if (!par) return -1;
        struct vnode *v = vfs_create(par, name, type == VD ? VD : VF);
        if (!v) return -1;
        if (type == VF && sz) vfs_write(v, (const char *)p, sz, 0);
        p += sz;
        if (type == VD) stack[depth + 1] = v;
    }
    return 0;
}

/* ---- disk access ---- */
static int rd(uint32_t lba, uint32_t n, uint8_t *buf) { while (n) { int c = n > 128 ? 128 : (int)n; if (ata_read(disk, lba, c, buf)) return -1; lba += c; n -= c; buf += c * 512; } return 0; }
static int wr(uint32_t lba, uint32_t n, const uint8_t *buf) { while (n) { int c = n > 128 ? 128 : (int)n; if (ata_write(disk, lba, c, buf)) return -1; lba += c; n -= c; buf += c * 512; } return 0; }

static int slot_lba(int s) { return (int)(FS_LBA + (uint32_t)s * slot_sectors); }
static int read_slot(int s, uint8_t **payload, struct hdr *h) {      /* validates; allocates the payload */
    uint8_t sec[512];
    if (rd((uint32_t)slot_lba(s), 1, sec)) return -1;
    memcpy(h, sec, sizeof *h);
    if (memcmp(h->magic, MAGIC, 8) || h->bytes > (slot_sectors - 1) * 512) return -1;
    uint32_t ns = (h->bytes + 511) / 512;
    uint8_t *b = kmalloc(ns * 512 + 512);
    if (!b) return -1;
    if (rd((uint32_t)slot_lba(s) + 1, ns, b) || crc32(b, h->bytes) != h->crc) { kfree(b); return -1; }
    *payload = b;
    return 0;
}

void pfs_mount(void) {
    ata_probe();
    disk = -1; mounted = 0; status = "no disk found";
    static uint8_t sec[512];
    const uint8_t *ram = (const uint8_t *)(uintptr_t)0x7C00;               /* our own boot sector, still in RAM */
    for (int i = 0; i < 4 && disk < 0; i++) {
        if (!ata_devs[i].present || ata_read(i, 0, 1, sec) || memcmp(sec, ram, 509)) continue;
        if (ata_devs[i].sectors < FS_LBA + 2 * MINSLOT) { status = "boot disk too small for persistence"; continue; }
        disk = i;
    }
    if (disk < 0) return;
    uint32_t room = (ata_devs[disk].sectors - FS_LBA) / 2;
    slot_sectors = room > MAXSLOT ? MAXSLOT : room;
    status = "not set up (run: fsformat YES)";
    struct hdr h[2]; uint8_t *pl[2] = { 0, 0 }; int ok[2];
    for (int s = 0; s < 2; s++) ok[s] = read_slot(s, &pl[s], &h[s]) == 0;
    int best = ok[0] && (!ok[1] || h[0].seq >= h[1].seq) ? 0 : ok[1] ? 1 : -1;
    if (best >= 0) {
        wipe(vfs_root());
        if (deser(pl[best], h[best].bytes, h[best].nodes)) { status = "snapshot damaged"; }
        else { mounted = 1; active = best; seq = h[best].seq; status = "mounted (files persist)"; }
    } else {
        pfs_format();
    }
    kfree(pl[0]); kfree(pl[1]);
    saved_gen = seen_gen = vfs_gen;
}

int pfs_save(void) {
    if (!mounted) return -1;
    uint32_t nodes = 0;
    size_t bytes = ser_size(vfs_root(), 0, &nodes);
    if (bytes > (slot_sectors - 1) * 512) { status = "filesystem full"; return -2; }
    uint32_t ns = (uint32_t)((bytes + 511) / 512);
    uint8_t *buf = kmalloc((ns + 1) * 512);
    if (!buf) return -3;
    memset(buf, 0, (ns + 1) * 512);
    ser_write(vfs_root(), 0, buf + 512);
    struct hdr h; memcpy(h.magic, MAGIC, 8); h.seq = seq + 1; h.bytes = (uint32_t)bytes; h.crc = crc32(buf + 512, bytes); h.nodes = nodes;
    memcpy(buf, &h, sizeof h);
    int tgt = active == 0 ? 1 : 0;                                          /* never touch the slot that is currently valid */
    int r = 0;
    if (ns && wr((uint32_t)slot_lba(tgt) + 1, ns, buf + 512)) r = -4;       /* payload first ... */
    if (!r && wr((uint32_t)slot_lba(tgt), 1, buf)) r = -5;                  /* ... header last: that is the commit */
    kfree(buf);
    if (r) { status = "write error"; return r; }
    active = tgt; seq = h.seq; saved_gen = vfs_gen; mounted = 1; status = "mounted (files persist)";
    return 0;
}

int pfs_format(void) {
    if (disk < 0) return -1;
    mounted = 1; active = -1; seq = 0;
    int r = pfs_save();
    if (r) mounted = 0;
    return r;
}
int pfs_mounted(void) { return mounted; }
const char *pfs_status(void) { return status; }

void pfs_poll(void) {
    if (!mounted || vfs_gen == saved_gen) return;
    unsigned long now = timer_ticks();
    if (vfs_gen != seen_gen) { seen_gen = vfs_gen; changed_at = now; return; }
    if (now - changed_at >= 150) pfs_save();                                /* 1.5 s after the last change */
}
