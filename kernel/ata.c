#include "ata.h"
#include "lib.h"

static inline void outb(uint16_t p, uint8_t v) { asm volatile("outb %0,%1" :: "a"(v), "Nd"(p)); }
static inline uint8_t inb(uint16_t p) { uint8_t v; asm volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }

struct ata_dev ata_devs[4];
#define ST_ERR 0x01
#define ST_DRQ 0x08
#define ST_DF  0x20
#define ST_BSY 0x80

static void delay400(struct ata_dev *d) { for (int i = 0; i < 4; i++) inb(d->ctl); }
static int wait_bsy(struct ata_dev *d) {
    for (long i = 0; i < 4000000; i++) if (!(inb(d->io + 7) & ST_BSY)) return 0;
    return -1;
}
static int wait_drq(struct ata_dev *d) {
    for (long i = 0; i < 4000000; i++) {
        uint8_t s = inb(d->io + 7);
        if (s & (ST_ERR | ST_DF)) return -1;
        if (!(s & ST_BSY) && (s & ST_DRQ)) return 0;
    }
    return -1;
}
static void select(struct ata_dev *d, uint32_t lba) {
    outb(d->io + 6, 0xE0 | (d->slave << 4) | ((lba >> 24) & 0x0F));
    delay400(d);
}

int ata_probe(void) {
    static const uint16_t io[2] = { 0x1F0, 0x170 }, ctl[2] = { 0x3F6, 0x376 };
    int found = 0;
    for (int i = 0; i < 4; i++) {
        struct ata_dev *d = &ata_devs[i];
        memset(d, 0, sizeof *d);
        d->io = io[i >> 1]; d->ctl = ctl[i >> 1]; d->slave = i & 1;
        if (inb(d->io + 7) == 0xFF) continue;                  /* floating bus: no controller */
        outb(d->ctl, 0x02);                                    /* nIEN: we poll */
        outb(d->io + 6, 0xA0 | (d->slave << 4)); delay400(d);
        outb(d->io + 2, 0); outb(d->io + 3, 0); outb(d->io + 4, 0); outb(d->io + 5, 0);
        outb(d->io + 7, 0xEC);                                 /* IDENTIFY */
        if (inb(d->io + 7) == 0) continue;                     /* no drive */
        if (wait_bsy(d)) continue;
        if (inb(d->io + 4) || inb(d->io + 5)) continue;        /* ATAPI / SATA signature: not supported */
        if (wait_drq(d)) continue;
        uint16_t id[256];
        for (int k = 0; k < 256; k++) { uint16_t v; asm volatile("inw %1,%0" : "=a"(v) : "Nd"((uint16_t)d->io)); id[k] = v; }
        for (int k = 0; k < 20; k++) { d->model[k * 2] = id[27 + k] >> 8; d->model[k * 2 + 1] = id[27 + k] & 255; }
        d->model[40] = 0;
        int l = 40; while (l > 0 && (d->model[l - 1] == ' ' || d->model[l - 1] == 0)) d->model[--l] = 0;
        d->sectors = ((uint32_t)id[61] << 16) | id[60];
        if (d->sectors >= 0x0FFFFFFF && (id[83] & 0x400)) d->sectors = ((uint32_t)id[101] << 16) | id[100];
        if (!d->sectors) continue;
        d->present = 1; found++;
    }
    return found;
}

static int setup(struct ata_dev *d, uint32_t lba, int n, uint8_t cmd) {
    if (wait_bsy(d)) return -1;
    select(d, lba);
    outb(d->io + 2, n & 0xFF);
    outb(d->io + 3, lba & 0xFF); outb(d->io + 4, (lba >> 8) & 0xFF); outb(d->io + 5, (lba >> 16) & 0xFF);
    outb(d->io + 7, cmd);
    return 0;
}
int ata_read(int di, uint32_t lba, int n, void *buf) {
    struct ata_dev *d = &ata_devs[di];
    if (!d->present || n < 1 || n > 128 || lba >= 0x0FFFFFFF) return -1;
    if (setup(d, lba, n, 0x20)) return -1;
    uint16_t *p = buf;
    for (int s = 0; s < n; s++) {
        if (wait_drq(d)) return -1;
        unsigned cnt = 256;
        asm volatile("rep insw" : "+D"(p), "+c"(cnt) : "d"((uint16_t)d->io) : "memory");
    }
    return 0;
}
int ata_write(int di, uint32_t lba, int n, const void *buf) {
    struct ata_dev *d = &ata_devs[di];
    if (!d->present || n < 1 || n > 128 || lba >= 0x0FFFFFFF) return -1;
    if (setup(d, lba, n, 0x30)) return -1;
    const uint16_t *p = buf;
    for (int s = 0; s < n; s++) {
        if (wait_drq(d)) return -1;
        unsigned cnt = 256;
        asm volatile("rep outsw" : "+S"(p), "+c"(cnt) : "d"((uint16_t)d->io) : "memory");
        delay400(d);
    }
    if (wait_bsy(d)) return -1;
    outb(d->io + 7, 0xE7);                                     /* flush cache */
    return wait_bsy(d);
}
