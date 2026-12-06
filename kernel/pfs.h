#pragma once
/* Persistent storage for the RAM filesystem: snapshots of the whole VFS tree on the boot disk (opt-in via `fsformat`).
 * Two alternating slots starting at LBA 2048; a slot is only trusted if its header and CRC match, so a power cut
 * during a save always leaves the previous snapshot intact. */
void pfs_mount(void);                   /* at boot, right after vfs_init(): finds the disk, replaces the tree with the saved one */
void pfs_poll(void);                    /* main loop: saves a moment after the last change */
int  pfs_save(void);                    /* 0 ok */
int  pfs_format(void);                  /* start using the boot disk for persistence (writes the first snapshot) */
int  pfs_mounted(void);
const char *pfs_status(void);           /* one-line human readable state */
