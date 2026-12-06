#include "pci.h"
static inline void outl(uint16_t p, uint32_t v) { asm volatile("outl %0,%1" :: "a"(v), "Nd"(p)); }
static inline uint32_t inl(uint16_t p) { uint32_t v; asm volatile("inl %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static struct pci_dev devs[48]; static int ndev;

static uint32_t cfg_r(int b, int d, int f, int off) { outl(0xCF8, 0x80000000u | (b << 16) | (d << 11) | (f << 8) | (off & 0xFC)); return inl(0xCFC); }
static void cfg_w(int b, int d, int f, int off, uint32_t v) { outl(0xCF8, 0x80000000u | (b << 16) | (d << 11) | (f << 8) | (off & 0xFC)); outl(0xCFC, v); }
uint32_t pci_read(const struct pci_dev *x, int off) { return cfg_r(x->bus, x->dev, x->fn, off); }
void pci_write(const struct pci_dev *x, int off, uint32_t v) { cfg_w(x->bus, x->dev, x->fn, off, v); }
void pci_enable(const struct pci_dev *x) { pci_write(x, 4, (pci_read(x, 4) | 7) & 0xFFFF); }

int pci_scan(void) {
    ndev = 0;
    for (int b = 0; b < 256; b++) for (int d = 0; d < 32; d++) {
        if ((cfg_r(b, d, 0, 0) & 0xFFFF) == 0xFFFF) continue;
        int nf = (cfg_r(b, d, 0, 0x0C) >> 16) & 0x80 ? 8 : 1;
        for (int f = 0; f < nf && ndev < 48; f++) {
            uint32_t id = cfg_r(b, d, f, 0);
            if ((id & 0xFFFF) == 0xFFFF) continue;
            struct pci_dev *x = &devs[ndev++];
            x->bus = b; x->dev = d; x->fn = f; x->vendor = id & 0xFFFF; x->device = id >> 16;
            uint32_t cl = cfg_r(b, d, f, 8); x->cls = cl >> 24; x->sub = (cl >> 16) & 255;
            for (int i = 0; i < 6; i++) x->bar[i] = cfg_r(b, d, f, 0x10 + 4 * i);
            x->irq = cfg_r(b, d, f, 0x3C) & 255;
        }
    }
    return ndev;
}
int pci_count(void) { return ndev; }
const struct pci_dev *pci_get(int i) { return i >= 0 && i < ndev ? &devs[i] : 0; }
const struct pci_dev *pci_find(uint16_t v, uint16_t d) { for (int i = 0; i < ndev; i++) if (devs[i].vendor == v && devs[i].device == d) return &devs[i]; return 0; }
