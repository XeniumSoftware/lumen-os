#pragma once
#include <stdint.h>
struct ata_dev { int present; uint16_t io, ctl; int slave; char model[41]; uint32_t sectors; };
extern struct ata_dev ata_devs[4];   /* 0 pri master, 1 pri slave, 2 sec master, 3 sec slave */
int ata_probe(void);                 /* returns number of ATA disks found */
int ata_read(int d, uint32_t lba, int n, void *buf);        /* 0 = ok, n <= 128 */
int ata_write(int d, uint32_t lba, int n, const void *buf); /* 0 = ok, n <= 128 */
