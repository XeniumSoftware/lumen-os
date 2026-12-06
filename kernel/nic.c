#include "nic.h"
#include "pci.h"
#include "mem.h"
#include "lib.h"

#ifdef __x86_64__
#define V2P(p) ((uint64_t)((uintptr_t)(p) - 0xFFFFFFFF80000000ull))     /* kernel statics live in the higher half */
#else
#define V2P(p) ((uint64_t)(uintptr_t)(p))
#endif
static inline void outb(uint16_t p, uint8_t v) { asm volatile("outb %0,%1" :: "a"(v), "Nd"(p)); }
static inline void outw(uint16_t p, uint16_t v) { asm volatile("outw %0,%1" :: "a"(v), "Nd"(p)); }
static inline void outl(uint16_t p, uint32_t v) { asm volatile("outl %0,%1" :: "a"(v), "Nd"(p)); }
static inline uint8_t inb(uint16_t p) { uint8_t v; asm volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline uint16_t inw(uint16_t p) { uint16_t v; asm volatile("inw %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline uint32_t inl(uint16_t p) { uint32_t v; asm volatile("inl %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static void udelay(int us) { for (int i = 0; i < us * 8; i++) inb(0x80); }       /* ~1 us per port 0x80 write */

static uint8_t mac[6];
static const char *name = "none";
static enum { NONE, E1000, RTL } kind;

/* ================= Intel e1000 ================= */
#define E_CTRL 0x0000
#define E_STATUS 0x0008
#define E_EERD 0x0014
#define E_IMC 0x00D8
#define E_RCTL 0x0100
#define E_TCTL 0x0400
#define E_TIPG 0x0410
#define E_RDBAL 0x2800
#define E_RDBAH 0x2804
#define E_RDLEN 0x2808
#define E_RDH 0x2810
#define E_RDT 0x2818
#define E_TDBAL 0x3800
#define E_TDBAH 0x3804
#define E_TDLEN 0x3808
#define E_TDH 0x3810
#define E_TDT 0x3818
#define E_MTA 0x5200
#define E_RAL 0x5400
#define E_RAH 0x5404
#define RXN 64
#define TXN 16
struct rxd { uint64_t addr; uint16_t len, csum; uint8_t status, err; uint16_t special; } __attribute__((packed));
struct txd { uint64_t addr; uint16_t len; uint8_t cso, cmd, status, css; uint16_t special; } __attribute__((packed));
static volatile uint8_t *mmio;
static struct rxd rxr[RXN] __attribute__((aligned(128)));
static struct txd txr[TXN] __attribute__((aligned(128)));
static uint8_t rxb[RXN][2048] __attribute__((aligned(16)));
static uint8_t txb[TXN][2048] __attribute__((aligned(16)));
static int rxcur, txtail;
static inline uint32_t er(int r) { return *(volatile uint32_t *)(mmio + r); }
static inline void ew(int r, uint32_t v) { *(volatile uint32_t *)(mmio + r) = v; }

static const uint16_t e1000_ids[] = { 0x100E, 0x100F, 0x1004, 0x1008, 0x1009, 0x100C, 0x100D, 0x1010, 0x1011, 0x1012, 0x1013, 0x1015, 0x1016,
    0x1017, 0x101E, 0x1026, 0x1027, 0x1028, 0x10D3, 0x10F5, 0x1502, 0x1503, 0x153A, 0x153B, 0x155A, 0x15A3, 0 };

static int e1000_init(const struct pci_dev *d) {
    uint32_t bar = d->bar[0];
    if (bar & 1) return 0;
    uint64_t base = bar & ~0xFull;
    pci_enable(d);
    mem_uncached(base, 0x20000);
    mmio = (volatile uint8_t *)(uintptr_t)base;
    ew(E_IMC, 0xFFFFFFFF);
    ew(E_RCTL, 0); ew(E_TCTL, 0);
    ew(E_CTRL, er(E_CTRL) | (1u << 26));                           /* reset */
    udelay(20000);
    for (int i = 0; i < 1000 && (er(E_CTRL) & (1u << 26)); i++) udelay(100);
    ew(E_IMC, 0xFFFFFFFF);
    ew(E_CTRL, (er(E_CTRL) | (1u << 6) | (1u << 5)) & ~((1u << 3) | (1u << 31) | (1u << 7)));   /* link up, auto speed; no PHY reset/ILOS */
    for (int i = 0; i < 128; i++) ew(E_MTA + 4 * i, 0);
    uint32_t lo = er(E_RAL), hi = er(E_RAH);
    if (!lo && !(hi & 0xFFFF)) {                                    /* not preloaded: read the EEPROM */
        for (int w = 0; w < 3; w++) {
            ew(E_EERD, 1u | ((uint32_t)w << 8));
            uint32_t v = 0;
            for (int i = 0; i < 10000; i++) { v = er(E_EERD); if (v & 0x10) break; udelay(10); }
            mac[2 * w] = (v >> 16) & 255; mac[2 * w + 1] = (v >> 24) & 255;
        }
    } else { for (int i = 0; i < 4; i++) mac[i] = (lo >> (8 * i)) & 255; mac[4] = hi & 255; mac[5] = (hi >> 8) & 255; }
    ew(E_RAL, mac[0] | (mac[1] << 8) | (mac[2] << 16) | ((uint32_t)mac[3] << 24));
    ew(E_RAH, mac[4] | (mac[5] << 8) | (1u << 31));
    memset(rxr, 0, sizeof rxr); memset(txr, 0, sizeof txr);
    for (int i = 0; i < RXN; i++) rxr[i].addr = V2P(rxb[i]);
    uint64_t rp = V2P(rxr), tp = V2P(txr);
    ew(E_RDBAL, (uint32_t)rp); ew(E_RDBAH, (uint32_t)(rp >> 32)); ew(E_RDLEN, sizeof rxr); ew(E_RDH, 0); ew(E_RDT, RXN - 1);
    ew(E_TDBAL, (uint32_t)tp); ew(E_TDBAH, (uint32_t)(tp >> 32)); ew(E_TDLEN, sizeof txr); ew(E_TDH, 0); ew(E_TDT, 0);
    rxcur = 0; txtail = 0;
    ew(E_RCTL, (1u << 1) | (1u << 15) | (1u << 26));                // enable, accept broadcast, strip CRC, 2 KiB buffers
    ew(E_TCTL, (1u << 1) | (1u << 3) | (0x0Fu << 4) | (0x40u << 12));
    ew(E_TIPG, 10 | (8 << 10) | (6 << 20));
    kind = E1000; name = "Intel e1000";
    return 1;
}
static int e1000_send(const void *f, int len) {
    int i = txtail;
    if (txr[i].cmd && !(txr[i].status & 1)) return -1;              // descriptor still owned by the card
    memcpy(txb[i], f, len);
    txr[i].addr = V2P(txb[i]); txr[i].len = (uint16_t)len; txr[i].cmd = 0x0B; txr[i].status = 0;   // EOP | IFCS | RS
    txtail = (i + 1) % TXN;
    ew(E_TDT, txtail);
    return 0;
}
static void e1000_poll(void (*rx)(const uint8_t *, int)) {
    while (rxr[rxcur].status & 1) {
        int len = rxr[rxcur].len;
        if (!(rxr[rxcur].err) && len > 0) rx(rxb[rxcur], len);
        rxr[rxcur].status = 0;
        ew(E_RDT, rxcur);
        rxcur = (rxcur + 1) % RXN;
    }
}

/* ================= Realtek RTL8139 ================= */
static uint16_t rio;
static uint8_t rtl_rx[8192 + 16 + 1536] __attribute__((aligned(16)));
static uint8_t rtl_tx[4][1792] __attribute__((aligned(16)));
static int rtl_cur; static uint32_t rtl_off;
static int rtl_init(const struct pci_dev *d) {
    if (!(d->bar[0] & 1)) return 0;
    rio = d->bar[0] & ~3u;
    pci_enable(d);
    outb(rio + 0x52, 0);                                            // power on
    outb(rio + 0x37, 0x10);                                         // reset
    for (int i = 0; i < 1000 && (inb(rio + 0x37) & 0x10); i++) udelay(100);
    for (int i = 0; i < 6; i++) mac[i] = inb(rio + i);
    outl(rio + 0x30, (uint32_t)V2P(rtl_rx));
    outw(rio + 0x3C, 0);
    outl(rio + 0x44, 0x0F | (1u << 7));                             // accept all/multicast/broadcast/own, WRAP
    outb(rio + 0x37, 0x0C);                                         // RX + TX enable
    rtl_cur = 0; rtl_off = 0;
    for (int i = 0; i < 4; i++) outl(rio + 0x10 + 4 * i, 1u << 13); // mark TX slots free
    kind = RTL; name = "Realtek RTL8139";
    return 1;
}
static int rtl_send(const void *f, int len) {
    if (!(inl(rio + 0x10 + 4 * rtl_cur) & (1u << 13))) return -1;   // OWN clear = still sending
    memcpy(rtl_tx[rtl_cur], f, len);
    if (len < 60) { memset(rtl_tx[rtl_cur] + len, 0, 60 - len); len = 60; }
    outl(rio + 0x20 + 4 * rtl_cur, (uint32_t)V2P(rtl_tx[rtl_cur]));
    outl(rio + 0x10 + 4 * rtl_cur, (uint32_t)len);
    rtl_cur = (rtl_cur + 1) & 3;
    return 0;
}
static void rtl_poll(void (*rx)(const uint8_t *, int)) {
    while (!(inb(rio + 0x37) & 1)) {
        uint32_t hdr = *(volatile uint32_t *)(rtl_rx + rtl_off);
        uint16_t st = hdr & 0xFFFF, len = hdr >> 16;
        if (!(st & 1) || len < 8 || len > 1600) { outb(rio + 0x37, 0x04); outb(rio + 0x37, 0x0C); rtl_off = 0; outw(rio + 0x38, 0xFFF0); break; }
        rx(rtl_rx + rtl_off + 4, len - 4);
        rtl_off = (rtl_off + len + 4 + 3) & ~3u;
        outw(rio + 0x38, (uint16_t)(rtl_off - 16));
        rtl_off %= 8192;
    }
}

/* ================= glue ================= */
int nic_init(void) {
    pci_scan();
    kind = NONE;
    for (int i = 0; i < pci_count(); i++) {
        const struct pci_dev *d = pci_get(i);
        if (d->cls != 2) continue;                                  // network controller
        if (d->vendor == 0x8086) for (int k = 0; e1000_ids[k]; k++) if (d->device == e1000_ids[k]) { if (e1000_init(d)) return 1; }
        if (d->vendor == 0x10EC && d->device == 0x8139) { if (rtl_init(d)) return 1; }
    }
    return 0;
}
const char *nic_name(void) { return name; }
const uint8_t *nic_mac(void) { return mac; }
int nic_link(void) { return kind == E1000 ? (er(E_STATUS) & 2) != 0 : kind == RTL ? !(inb(rio + 0x58) & 4) : 0; }
int nic_send(const void *f, int len) { if (len > 1514) return -1; return kind == E1000 ? e1000_send(f, len) : kind == RTL ? rtl_send(f, len) : -1; }
void nic_poll(void (*rx)(const uint8_t *, int)) { if (kind == E1000) e1000_poll(rx); else if (kind == RTL) rtl_poll(rx); }
