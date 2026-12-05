#pragma once
#include <stdint.h>
#define BOOT_MAGIC 0x4E4D554C /* 'LUMN' */
struct e820 { uint64_t base, len; uint32_t type, attr; };
struct bootinfo {                       /* written by boot/stage2.asm at physical 0x1000 */
    uint32_t magic, fb_addr, fb_pitch, fb_w, fb_h, fb_bpp;
    uint8_t rpos, gpos, bpos, pad;
    uint32_t mmap_count;
    uint8_t reserved[0x100 - 32];
    struct e820 mmap[64];
};
void serial_puts(const char *s);
