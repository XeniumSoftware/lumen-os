#include "installer.h"
#include "gfx.h"
#include "lib.h"
#include "ata.h"

#define TB 30
#define INK RGB(28, 28, 32)
#define GREY RGB(110, 114, 126)
enum { S_WELCOME, S_DISK, S_CONFIRM, S_DONE, S_FAIL };
enum { B_NEXT = 1, B_BACK, B_INSTALL, B_RESTART, B_RESCAN, B_DISK0 = 10 };

static const struct bootinfo *bi;
static int step, sel = -1, nlist, list[4], lumen[4];
static const char *failmsg;
static struct { int x, y, w, h, id; } hit[12];
static int nhit;

void installer_init(const struct bootinfo *b) { bi = b; step = S_WELCOME; sel = -1; }

/* ---------- helpers ---------- */
static char *u2s(char *p, uint32_t v) {
    char t[12]; int i = 0;
    do { t[i++] = '0' + v % 10; v /= 10; } while (v);
    while (i) *p++ = t[--i];
    return p;
}
static void fmt_size(char *o, uint32_t sectors) {
    uint32_t mb = sectors / 2048;
    char *p = o;
    if (mb >= 1024) { p = u2s(p, mb / 1024); *p++ = '.'; p = u2s(p, (mb % 1024) * 10 / 1024); memcpy(p, " GB", 4); }
    else { p = u2s(p, mb); memcpy(p, " MB", 4); }
}
static void scan(void) {
    ata_probe();
    nlist = 0; sel = -1;
    const uint8_t *ram = (const uint8_t *)(uintptr_t)0x7C00;       /* our own first sector, still in RAM */
    static uint8_t sec[512];
    for (int i = 0; i < 4; i++) {
        if (!ata_devs[i].present) continue;
        lumen[nlist] = 0;
        if (!ata_read(i, 0, 1, sec) && !memcmp(sec, ram, 509)) lumen[nlist] = 1;
        list[nlist++] = i;
    }
}
static void button(int x, int y, int w, int h, const char *label, int style, int id) {
    uint32_t fill = style == 0 ? RGB(10, 110, 255) : style == 2 ? RGB(220, 60, 60) : style == 3 ? RGB(214, 216, 224) : RGB(226, 228, 236);
    uint32_t txt = style == 1 ? INK : style == 3 ? RGB(150, 152, 162) : 0xFFFFFF;
    gfx_rrect(x, y, w, h, 8, fill, 255);
    gfx_text(FONT_BOLD, x + (w - gfx_text_w(FONT_BOLD, label)) / 2, y + (h - 16) / 2 - 1, label, txt, 255);
    if (style != 3 && nhit < 12) hit[nhit++] = (typeof(hit[0])){ x, y, w, h, id };
}
static void line(int x, int y, const char *s, uint32_t c) { gfx_text(FONT_REGULAR, x, y, s, c, 255); }

/* ---------- the install itself ---------- */
static const char *xfer(int d, uint32_t lba, const uint8_t *src, uint32_t n, uint8_t *tmp) {
    for (uint32_t done = 0; done < n;) {
        int c = n - done > 64 ? 64 : (int)(n - done);
        if (ata_write(d, lba + done, c, src + done * 512)) return "Writing to the disk failed.";
        if (ata_read(d, lba + done, c, tmp)) return "Reading back from the disk failed.";
        if (memcmp(tmp, src + done * 512, c * 512)) return "Verification failed: the disk returned different data.";
        done += c;
    }
    return 0;
}
static const char *do_install(int d) {
    uint32_t ks = bi->ksect, kl = bi->klba, s2 = bi->s2sect;
    if (!ks || ks > 768 || kl != 1 + s2) return "Boot information looks wrong; refusing to install.";
    if (ata_devs[d].sectors < kl + ks + 16) return "That disk is too small.";
    uint8_t *img = kmalloc((1 + s2) * 512), *tmp = kmalloc(64 * 512);
    if (!img || !tmp) { kfree(img); kfree(tmp); return "Out of memory."; }
    /* pristine copies of stage 1 / stage 2 from the bootloader's RAM */
    memcpy(img, (void *)(uintptr_t)0x7C00, 512); img[509] = 0;
    memcpy(img + 512, (void *)(uintptr_t)0x7E00, s2 * 512);
    uint8_t *mut = img + 512 + s2 * 512 - 64;
    memset(mut, 0, 64); mut[0] = 0x10;
    const char *e = xfer(d, 0, img, 1 + s2, tmp);
    if (!e) e = xfer(d, kl, (const uint8_t *)(uintptr_t)0x10000, ks, tmp);   /* staged kernel image */
    kfree(img); kfree(tmp);
    return e;
}

/* ---------- drawing ---------- */
void installer_draw(int x, int y, int w, int h) {
    nhit = 0;
    int px = x + 36, by = y + h - 62;
    char b[96], *p;
    if (step <= S_CONFIRM) {
        p = b; memcpy(p, "Step ", 5); p += 5; p = u2s(p, step + 1); memcpy(p, " of 3", 6);
        gfx_text(FONT_SMALL, x + w - 36 - gfx_text_w(FONT_SMALL, b), y + 44, b, GREY, 255);
    }
    if (step == S_WELCOME) {
        gfx_text(FONT_TITLE, px, y + 52, "Install Lumen OS", INK, 255);
        line(px, y + 100, "Copy Lumen OS to a disk so it starts on its own,", RGB(60, 62, 72));
        line(px, y + 124, "without the USB stick or install medium.", RGB(60, 62, 72));
        gfx_rrect(px, y + 166, w - 72, 118, 10, RGB(240, 241, 246), 255);
        line(px + 18, y + 180, "This will:", INK);
        p = b; memcpy(p, "Write the bootloader and kernel (", 33); p += 33; p = u2s(p, bi->ksect / 2 + 1); memcpy(p, " KB) to the disk", 17);
        line(px + 18, y + 206, b, RGB(60, 62, 72));
        line(px + 18, y + 230, "Erase the start of the disk you choose", RGB(60, 62, 72));
        line(px + 18, y + 254, "Work with ATA / IDE disks (AHCI and NVMe are not supported yet)", RGB(60, 62, 72));
        button(x + w - 36 - 130, by, 130, 38, "Continue", 0, B_NEXT);
    } else if (step == S_DISK) {
        gfx_text(FONT_TITLE, px, y + 52, "Choose a disk", INK, 255);
        if (!nlist) {
            line(px, y + 108, "No ATA / IDE disk was found.", INK);
            line(px, y + 134, "Add a disk to the machine (in QEMU: a second -drive), then rescan.", GREY);
            button(x + w - 36 - 130, by, 130, 38, "Rescan", 0, B_RESCAN);
        }
        for (int i = 0; i < nlist && i < 4; i++) {
            struct ata_dev *d = &ata_devs[list[i]];
            int ry = y + 104 + i * 58, on = (i == sel);
            gfx_rrect(px, ry, w - 72, 50, 10, on ? RGB(10, 110, 255) : RGB(214, 216, 224), 255);
            gfx_rrect(px + 2, ry + 2, w - 76, 46, 9, on ? RGB(232, 242, 255) : RGB(250, 250, 252), 255);
            gfx_circle(px + 24, ry + 25, 8, on ? RGB(10, 110, 255) : RGB(190, 192, 200), 255);
            gfx_circle(px + 24, ry + 25, on ? 4 : 6, on ? 0xFFFFFF : RGB(250, 250, 252), 255);
            gfx_text(FONT_BOLD, px + 48, ry + 6, d->model[0] ? d->model : "Unnamed disk", INK, 255);
            static const char *bus[4] = { "Primary master", "Primary slave", "Secondary master", "Secondary slave" };
            char sz[24]; fmt_size(sz, d->sectors);
            p = b; memcpy(p, sz, strlen(sz)); p += strlen(sz); memcpy(p, "  -  ", 5); p += 5;
            memcpy(p, bus[list[i]], strlen(bus[list[i]]) + 1);
            gfx_text(FONT_SMALL, px + 48, ry + 29, b, GREY, 255);
            if (lumen[i]) gfx_text(FONT_SMALL, x + w - 36 - 20 - gfx_text_w(FONT_SMALL, "Lumen found"), ry + 29, "Lumen found", RGB(30, 150, 60), 255);
            if (nhit < 12) hit[nhit++] = (typeof(hit[0])){ px, ry, w - 72, 50, B_DISK0 + i };
        }
        button(px, by, 100, 38, "Back", 1, B_BACK);
        button(x + w - 36 - 130, by, 130, 38, "Continue", sel >= 0 ? 0 : 3, B_NEXT);
    } else if (step == S_CONFIRM) {
        struct ata_dev *d = &ata_devs[list[sel]];
        char sz[24]; fmt_size(sz, d->sectors);
        gfx_text(FONT_TITLE, px, y + 52, "Ready to install", INK, 255);
        gfx_rrect(px, y + 104, w - 72, 96, 10, RGB(255, 236, 234), 255);
        gfx_circle(px + 26, y + 152, 12, RGB(220, 60, 60), 255);
        gfx_text(FONT_BOLD, px + 22, y + 142, "!", 0xFFFFFF, 255);
        line(px + 54, y + 118, "The start of this disk will be erased:", INK);
        p = b; memcpy(p, d->model, strlen(d->model)); p += strlen(d->model); memcpy(p, "  (", 3); p += 3; memcpy(p, sz, strlen(sz)); p += strlen(sz); *p++ = ')'; *p = 0;
        gfx_text(FONT_BOLD, px + 54, y + 146, b, INK, 255);
        line(px + 54, y + 170, "Only the bootloader and kernel area is written.", GREY);
        line(px, y + 226, "After installing, remove the install medium and restart.", RGB(60, 62, 72));
        button(px, by, 100, 38, "Back", 1, B_BACK);
        button(x + w - 36 - 170, by, 170, 38, "Erase and Install", 2, B_INSTALL);
    } else if (step == S_DONE) {
        gfx_circle(x + w / 2, y + 120, 34, RGB(40, 200, 64), 255);
        gfx_text(FONT_TITLE, x + w / 2 - gfx_text_w(FONT_TITLE, "OK") / 2, y + 104, "OK", 0xFFFFFF, 255);
        const char *t = "Lumen OS is installed";
        gfx_text(FONT_TITLE, x + (w - gfx_text_w(FONT_TITLE, t)) / 2, y + 176, t, INK, 255);
        const char *a = "The disk was written and verified. Remove the install medium,";
        const char *c = "then restart to boot Lumen OS from the disk.";
        line(x + (w - gfx_text_w(FONT_REGULAR, a)) / 2, y + 226, a, RGB(60, 62, 72));
        line(x + (w - gfx_text_w(FONT_REGULAR, c)) / 2, y + 250, c, RGB(60, 62, 72));
        button(x + (w - 150) / 2, by, 150, 38, "Restart", 0, B_RESTART);
    } else {
        gfx_circle(x + w / 2, y + 120, 34, RGB(220, 60, 60), 255);
        gfx_text(FONT_TITLE, x + w / 2 - gfx_text_w(FONT_TITLE, "!") / 2, y + 104, "!", 0xFFFFFF, 255);
        const char *t = "Installation failed";
        gfx_text(FONT_TITLE, x + (w - gfx_text_w(FONT_TITLE, t)) / 2, y + 176, t, INK, 255);
        line(x + (w - gfx_text_w(FONT_REGULAR, failmsg)) / 2, y + 226, failmsg, RGB(60, 62, 72));
        button(x + (w - 150) / 2, by, 150, 38, "Back", 1, B_BACK);
    }
}

void installer_click(int mx, int my) {
    for (int i = 0; i < nhit; i++) {
        if (mx < hit[i].x || mx >= hit[i].x + hit[i].w || my < hit[i].y || my >= hit[i].y + hit[i].h) continue;
        int id = hit[i].id;
        if (id >= B_DISK0) sel = id - B_DISK0;
        else if (id == B_NEXT) { if (step == S_WELCOME) { scan(); step = S_DISK; } else if (step == S_DISK && sel >= 0) step = S_CONFIRM; }
        else if (id == B_BACK) { step = (step == S_FAIL) ? S_DISK : step - 1; }
        else if (id == B_RESCAN) scan();
        else if (id == B_INSTALL) { failmsg = do_install(list[sel]); step = failmsg ? S_FAIL : S_DONE; }
        else if (id == B_RESTART) asm volatile("outb %0,%1" :: "a"((unsigned char)0xFE), "Nd"((unsigned short)0x64));
        return;
    }
}
