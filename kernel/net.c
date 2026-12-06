#include "net.h"
#include "nic.h"
#include "lib.h"
#include "input.h"
#include "boot.h"
#include "tls.h"

struct netcfg net;
static int have_nic;

static inline uint16_t be16(uint16_t v) { return (uint16_t)((v << 8) | (v >> 8)); }
static inline uint32_t be32(uint32_t v) { return __builtin_bswap32(v); }
#define NOW() timer_ticks()

/* ---------- small helpers ---------- */
void ip_str(uint32_t ip, char *o) {
    for (int i = 0; i < 4; i++) {
        unsigned v = (ip >> (24 - 8 * i)) & 255;
        char t[4]; int n = 0; do { t[n++] = '0' + v % 10; v /= 10; } while (v);
        while (n) *o++ = t[--n];
        if (i < 3) *o++ = '.';
    }
    *o = 0;
}
int ip_parse(const char *s, uint32_t *ip) {
    uint32_t r = 0; int parts = 0;
    for (;;) {
        if (*s < '0' || *s > '9') return 0;
        unsigned v = 0; while (*s >= '0' && *s <= '9') { v = v * 10 + (*s++ - '0'); if (v > 255) return 0; }
        r = (r << 8) | v; parts++;
        if (*s == '.') { s++; continue; }
        break;
    }
    if (*s || parts != 4) return 0;
    *ip = r; return 1;
}
static uint32_t csum_add(uint32_t sum, const void *d, int n) {
    const uint8_t *p = d;
    while (n > 1) { sum += (uint32_t)((p[0] << 8) | p[1]); p += 2; n -= 2; }
    if (n) sum += (uint32_t)(p[0] << 8);
    return sum;
}
static uint16_t csum_fin(uint32_t sum) { while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16); return (uint16_t)~sum; }

/* ---------- Ethernet / ARP ---------- */
struct eth { uint8_t dst[6], src[6]; uint16_t type; } __attribute__((packed));
struct arp { uint16_t hw, proto; uint8_t hl, pl; uint16_t op; uint8_t sha[6]; uint32_t spa; uint8_t tha[6]; uint32_t tpa; } __attribute__((packed));
struct ip4h { uint8_t vihl, tos; uint16_t len, id, frag; uint8_t ttl, proto; uint16_t sum; uint32_t src, dst; } __attribute__((packed));
static const uint8_t BCAST[6] = { 255, 255, 255, 255, 255, 255 };

static struct { uint32_t ip; uint8_t mac[6]; int valid; } arpc[8];
static int arp_next;
static uint8_t pend[1600]; static int pend_len; static uint32_t pend_ip; static unsigned long pend_at;

static void send_arp(int op, uint32_t tip, const uint8_t *tmac) {
    uint8_t f[sizeof(struct eth) + sizeof(struct arp)];
    struct eth *e = (void *)f; struct arp *a = (void *)(e + 1);
    memcpy(e->dst, op == 1 ? BCAST : tmac, 6); memcpy(e->src, nic_mac(), 6); e->type = be16(0x0806);
    a->hw = be16(1); a->proto = be16(0x0800); a->hl = 6; a->pl = 4; a->op = be16((uint16_t)op);
    memcpy(a->sha, nic_mac(), 6); a->spa = be32(net.ip); memcpy(a->tha, op == 1 ? (const uint8_t *)"\0\0\0\0\0" : tmac, 6); a->tpa = be32(tip);
    nic_send(f, sizeof f);
}
static int arp_lookup(uint32_t ip, uint8_t *mac) {
    for (int i = 0; i < 8; i++) if (arpc[i].valid && arpc[i].ip == ip) { memcpy(mac, arpc[i].mac, 6); return 1; }
    return 0;
}
static void arp_learn(uint32_t ip, const uint8_t *mac) {
    int slot = -1;
    for (int i = 0; i < 8; i++) if (arpc[i].valid && arpc[i].ip == ip) slot = i;
    if (slot < 0) { slot = arp_next; arp_next = (arp_next + 1) % 8; }
    arpc[slot].ip = ip; memcpy(arpc[slot].mac, mac, 6); arpc[slot].valid = 1;
    if (pend_len && pend_ip == ip) {                                 /* a packet was waiting for this address */
        memcpy(pend, mac, 6); nic_send(pend, pend_len); pend_len = 0;
    }
}

/* send an IP packet (payload already built) */
static void ip_send(uint32_t dst, int proto, const uint8_t *payload, int plen) {
    static uint8_t f[1600]; static uint16_t ipid = 1;
    if (plen > 1480 || !have_nic) return;
    struct eth *e = (void *)f; struct ip4h *h = (void *)(e + 1);
    memcpy(e->src, nic_mac(), 6); e->type = be16(0x0800);
    h->vihl = 0x45; h->tos = 0; h->len = be16((uint16_t)(20 + plen)); h->id = be16(ipid++); h->frag = 0; h->ttl = 64; h->proto = (uint8_t)proto;
    h->sum = 0; h->src = be32(net.ip); h->dst = be32(dst);
    h->sum = be16(csum_fin(csum_add(0, h, 20)));
    memcpy((uint8_t *)(h + 1), payload, plen);
    int total = (int)sizeof(struct eth) + 20 + plen;
    uint32_t hop = dst;
    if (dst == 0xFFFFFFFFu || (net.mask && dst == (net.ip | ~net.mask))) { memcpy(e->dst, BCAST, 6); nic_send(f, total); return; }
    if (net.mask && (dst & net.mask) != (net.ip & net.mask)) hop = net.gw;
    uint8_t mac[6];
    if (arp_lookup(hop, mac)) { memcpy(e->dst, mac, 6); nic_send(f, total); return; }
    if (!pend_len) { memcpy(pend, f, total); pend_len = total; pend_ip = hop; pend_at = NOW(); }   /* park it, ask who has the address */
    send_arp(1, hop, BCAST);
}

/* ---------- UDP ---------- */
struct udph { uint16_t sp, dp, len, sum; } __attribute__((packed));
typedef void (*udp_cb)(uint32_t sip, uint16_t sport, const uint8_t *d, int n);
static struct { uint16_t port; udp_cb cb; } usock[6];
static void udp_bind(uint16_t port, udp_cb cb) {
    for (int i = 0; i < 6; i++) if (usock[i].port == port || !usock[i].port) { usock[i].port = port; usock[i].cb = cb; return; }
}
static void udp_unbind(uint16_t port) { for (int i = 0; i < 6; i++) if (usock[i].port == port) usock[i].port = 0; }
static void udp_send(uint32_t dst, uint16_t sp, uint16_t dp, const void *d, int n) {
    uint8_t buf[1500]; struct udph *u = (void *)buf;
    if (n > 1400) return;
    u->sp = be16(sp); u->dp = be16(dp); u->len = be16((uint16_t)(8 + n)); u->sum = 0;
    memcpy(buf + 8, d, n);
    uint8_t ph[12]; uint32_t s = be32(net.ip), t = be32(dst);
    memcpy(ph, &s, 4); memcpy(ph + 4, &t, 4); ph[8] = 0; ph[9] = 17; ph[10] = (8 + n) >> 8; ph[11] = (uint8_t)(8 + n);
    uint16_t c = csum_fin(csum_add(csum_add(0, ph, 12), buf, 8 + n));
    u->sum = be16(c ? c : 0xFFFF);
    ip_send(dst, 17, buf, 8 + n);
}

/* ---------- DHCP ---------- */
static enum { D_IDLE, D_DISCOVER, D_REQUEST, D_BOUND } dstate;
static uint32_t dxid, d_offer, d_server; static unsigned long d_at; static int d_tries;
static void dhcp_send(int type) {
    uint8_t m[300]; memset(m, 0, sizeof m);
    m[0] = 1; m[1] = 1; m[2] = 6; dxid = dxid ? dxid : 0x4C554D31 ^ (uint32_t)NOW();
    uint32_t x = be32(dxid); memcpy(m + 4, &x, 4); m[10] = 0x80;     // broadcast flag
    memcpy(m + 28, nic_mac(), 6);
    m[236] = 0x63; m[237] = 0x82; m[238] = 0x53; m[239] = 0x63;
    int o = 240;
    m[o++] = 53; m[o++] = 1; m[o++] = (uint8_t)type;
    if (type == 3) { m[o++] = 50; m[o++] = 4; uint32_t v = be32(d_offer); memcpy(m + o, &v, 4); o += 4; m[o++] = 54; m[o++] = 4; v = be32(d_server); memcpy(m + o, &v, 4); o += 4; }
    m[o++] = 55; m[o++] = 3; m[o++] = 1; m[o++] = 3; m[o++] = 6;
    m[o++] = 255;
    uint32_t keep = net.ip; net.ip = 0;
    udp_send(0xFFFFFFFFu, 68, 67, m, o < 300 ? 300 : o);
    net.ip = keep;
}
static void dhcp_rx(uint32_t sip, uint16_t sport, const uint8_t *d, int n) {
    (void)sip; (void)sport;
    if (n < 244 || d[0] != 2 || memcmp(d + 28, nic_mac(), 6) || d[236] != 0x63) return;
    uint32_t x; memcpy(&x, d + 4, 4); if (be32(x) != dxid) return;
    uint32_t yi; memcpy(&yi, d + 16, 4); yi = be32(yi);
    int type = 0; uint32_t mask = 0, gw = 0, dns = 0, srv = 0;
    for (int i = 240; i + 1 < n && d[i] != 255;) {
        if (d[i] == 0) { i++; continue; }
        int l = d[i + 1]; if (i + 2 + l > n) break;
        uint32_t v = 0; if (l >= 4) { memcpy(&v, d + i + 2, 4); v = be32(v); }
        switch (d[i]) { case 53: type = d[i + 2]; break; case 1: mask = v; break; case 3: gw = v; break; case 6: dns = v; break; case 54: srv = v; break; }
        i += 2 + l;
    }
    if (type == 2 && dstate == D_DISCOVER) { d_offer = yi; d_server = srv; dstate = D_REQUEST; d_at = NOW(); d_tries = 0; dhcp_send(3); }
    else if (type == 5 && dstate == D_REQUEST) {
        net.ip = yi; net.mask = mask ? mask : IP4(255, 255, 255, 0); net.gw = gw; net.dns = dns ? dns : gw; net.configured = 1; dstate = D_BOUND;
        char a[16]; ip_str(yi, a); serial_puts("lumen: dhcp lease "); serial_puts(a); serial_puts("\n");
        if (gw) send_arp(1, gw, BCAST);
    }
}
void net_dhcp_restart(void) {
    if (!have_nic) return;
    net.ip = net.mask = net.gw = net.dns = 0; net.configured = 0;
    dstate = D_DISCOVER; dxid = 0; d_tries = 0; d_at = NOW();
    udp_bind(68, dhcp_rx); dhcp_send(1);
}
static void dhcp_tick(void) {
    if (dstate == D_BOUND || dstate == D_IDLE) return;
    if (NOW() - d_at < 300) return;
    d_at = NOW();
    if (++d_tries > 8) { dstate = D_IDLE; serial_puts("lumen: dhcp gave up\n"); return; }
    dhcp_send(dstate == D_DISCOVER ? 1 : 3);
}

/* ---------- DNS ---------- */
struct dnsq { int used; uint16_t id, sport; char name[64]; void (*cb)(void *, uint32_t); void *ctx; unsigned long at; int tries; } dq[4];
static struct { char name[64]; uint32_t ip; } dcache[8]; static int dcn;
static void dns_send(struct dnsq *q) {
    uint8_t m[300]; memset(m, 0, 12);
    m[0] = q->id >> 8; m[1] = (uint8_t)q->id; m[2] = 1; m[5] = 1;             // RD, 1 question
    int o = 12;
    const char *p = q->name;
    while (*p) {
        const char *e = p; while (*e && *e != '.') e++;
        int l = (int)(e - p); if (l == 0 || l > 63 || o + l + 6 > 290) return;
        m[o++] = (uint8_t)l; memcpy(m + o, p, l); o += l;
        p = *e ? e + 1 : e;
    }
    m[o++] = 0; m[o++] = 0; m[o++] = 1; m[o++] = 0; m[o++] = 1;               // A, IN
    udp_send(net.dns, q->sport, 53, m, o);
}
static void dns_rx(uint32_t sip, uint16_t sport, const uint8_t *d, int n) {
    (void)sip; (void)sport;
    if (n < 12) return;
    uint16_t id = (uint16_t)((d[0] << 8) | d[1]);
    for (int k = 0; k < 4; k++) {
        struct dnsq *q = &dq[k];
        if (!q->used || q->id != id) continue;
        uint32_t ip = 0; int an = (d[6] << 8) | d[7], rc = d[3] & 15;
        int o = 12;
        for (int i = 0; i < (d[4] << 8 | d[5]) && o < n; i++) { while (o < n && d[o]) o += (d[o] & 0xC0) == 0xC0 ? 2 : d[o] + 1; o += (d[o - 0] ? 0 : 1); o += 4; }
        if (!rc) for (int i = 0; i < an && o + 12 <= n; i++) {
            if ((d[o] & 0xC0) == 0xC0) o += 2; else { while (o < n && d[o]) o += d[o] + 1; o++; }
            if (o + 10 > n) break;
            int type = (d[o] << 8) | d[o + 1], rl = (d[o + 8] << 8) | d[o + 9]; o += 10;
            if (type == 1 && rl == 4 && o + 4 <= n) { ip = IP4(d[o], d[o + 1], d[o + 2], d[o + 3]); break; }
            o += rl;
        }
        q->used = 0; udp_unbind(q->sport);
        if (ip) { strncpy_(dcache[dcn % 8].name, q->name, 63); dcache[dcn % 8].ip = ip; dcn++; }
        q->cb(q->ctx, ip);
        return;
    }
}
void net_resolve(const char *host, void (*cb)(void *, uint32_t), void *ctx) {
    uint32_t ip;
    if (ip_parse(host, &ip)) { cb(ctx, ip); return; }
    for (int i = 0; i < 8 && i < dcn; i++) if (!strcmp(dcache[i].name, host)) { cb(ctx, dcache[i].ip); return; }
    if (!net.dns || strlen(host) > 63) { cb(ctx, 0); return; }
    static uint16_t nid = 0x1234, nport = 49152;
    for (int k = 0; k < 4; k++) if (!dq[k].used) {
        struct dnsq *q = &dq[k]; memset(q, 0, sizeof *q);
        q->used = 1; q->id = nid++; q->sport = nport++; if (nport > 60000) nport = 49152;
        strcpy(q->name, host); q->cb = cb; q->ctx = ctx; q->at = NOW();
        udp_bind(q->sport, dns_rx); dns_send(q);
        return;
    }
    cb(ctx, 0);
}
static void dns_tick(void) {
    for (int k = 0; k < 4; k++) {
        struct dnsq *q = &dq[k];
        if (!q->used || NOW() - q->at < 150) continue;
        q->at = NOW();
        if (++q->tries > 4) { q->used = 0; udp_unbind(q->sport); q->cb(q->ctx, 0); }
        else dns_send(q);
    }
}

/* ---------- ICMP / ping ---------- */
struct icmph { uint8_t type, code; uint16_t sum, id, seq; } __attribute__((packed));
static struct { int active; uint32_t ip; char host[48]; int sent, got; unsigned long next_at, sent_at[4]; say_fn say; unsigned long deadline; } pg;
static void say_num(char *o, const char *a, unsigned long v, const char *b) { strcpy(o, a); utoa_dec(v, o + strlen(o)); strcpy(o + strlen(o), b); }
static void icmp_send(uint32_t dst, int type, uint16_t id, uint16_t seq, const uint8_t *data, int n) {
    uint8_t b[64]; struct icmph *h = (void *)b;
    h->type = (uint8_t)type; h->code = 0; h->sum = 0; h->id = be16(id); h->seq = be16(seq);
    memcpy(b + 8, data, n);
    h->sum = be16(csum_fin(csum_add(0, b, 8 + n)));
    ip_send(dst, 1, b, 8 + n);
}
static void icmp_rx(uint32_t src, const uint8_t *d, int n) {
    if (n < 8) return;
    const struct icmph *h = (const void *)d;
    if (h->type == 8) { icmp_send(src, 0, be16(h->id), be16(h->seq), d + 8, n - 8 > 32 ? 32 : n - 8); return; }
    if (h->type == 0 && pg.active && be16(h->id) == 0x4C55) {
        unsigned s = be16(h->seq);
        if (s < 4 && pg.sent_at[s]) {
            char l[96], ip[16]; ip_str(src, ip);
            unsigned long ms = (NOW() - pg.sent_at[s]) * 10;
            strcpy(l, "reply from "); strcpy(l + strlen(l), ip); say_num(l + strlen(l), ": seq=", s + 1, " time="); say_num(l + strlen(l), "", ms, " ms\n");
            pg.say(l); pg.got++; pg.sent_at[s] = 0;
        }
    }
}
static void ping_go(void *ctx, uint32_t ip) {
    (void)ctx;
    if (!pg.active) return;
    if (!ip) { pg.say("ping: cannot resolve host\n"); pg.active = 0; return; }
    pg.ip = ip; pg.next_at = NOW();
    char l[96], a[16]; ip_str(ip, a); strcpy(l, "PING "); strcpy(l + 5, pg.host); strcpy(l + strlen(l), " ("); strcpy(l + strlen(l), a); strcpy(l + strlen(l), ")\n");
    pg.say(l);
}
void net_ping(const char *host, say_fn say) {
    if (!have_nic || !net.configured) { say("ping: network is not configured (see ifconfig)\n"); return; }
    if (pg.active) { say("ping: already running\n"); return; }
    memset(&pg, 0, sizeof pg); pg.active = 1; pg.say = say; strncpy_(pg.host, host, 47);
    pg.deadline = 0;
    net_resolve(host, ping_go, 0);
}
static void ping_tick(void) {
    if (!pg.active || !pg.ip) return;
    if (pg.sent < 4 && NOW() >= pg.next_at) {
        uint8_t data[32]; for (int i = 0; i < 32; i++) data[i] = (uint8_t)('a' + i % 23);
        pg.sent_at[pg.sent] = NOW() ? NOW() : 1;
        icmp_send(pg.ip, 8, 0x4C55, (uint16_t)pg.sent, data, 32);
        pg.sent++; pg.next_at = NOW() + 100; if (pg.sent == 4) pg.deadline = NOW() + 200;
    } else if (pg.sent == 4 && (NOW() >= pg.deadline || pg.got == 4)) {
        char l[96]; say_num(l, "", 4, " sent, "); say_num(l + strlen(l), "", pg.got, " received\n");
        pg.say(l); pg.active = 0;
    }
}

/* ---------- TCP ---------- */
struct tcph { uint16_t sp, dp; uint32_t seq, ack; uint8_t off, flags; uint16_t win, sum, urg; } __attribute__((packed));
enum { T_FREE, T_SYN, T_EST, T_FIN1, T_FIN2, T_CLOSEW, T_LAST };
#define F_FIN 1
#define F_SYN 2
#define F_RST 4
#define F_PSH 8
#define F_ACK 16
#define MSS 1400
struct tcb {
    int state; uint32_t rip; uint16_t rport, lport; uint32_t snd_una, snd_nxt, rcv_nxt;
    uint8_t un[MSS]; int un_len, un_flags; unsigned long rto_at; int tries; int want_close;
    uint8_t sq[4096]; int sq_len;                              /* bytes waiting for the single in-flight segment to be acknowledged */
    void (*on_open)(void *); void (*on_data)(void *, const uint8_t *, int); void (*on_close)(void *, int); void *ctx;
};
static struct tcb tcbs[4];
static void tcp_xmit(struct tcb *t, uint32_t seq, int flags, const uint8_t *d, int n) {
    uint8_t b[sizeof(struct tcph) + MSS + 4]; struct tcph *h = (void *)b;
    h->sp = be16(t->lport); h->dp = be16(t->rport); h->seq = be32(seq); h->ack = be32(flags & F_ACK ? t->rcv_nxt : 0);
    h->off = 5 << 4; h->flags = (uint8_t)flags; h->win = be16(8192); h->sum = 0; h->urg = 0;
    int hl = 20;
    if (flags & F_SYN) { b[20] = 2; b[21] = 4; b[22] = MSS >> 8; b[23] = (uint8_t)MSS; h->off = 6 << 4; hl = 24; }
    if (n) memcpy(b + hl, d, n);
    uint8_t ph[12]; uint32_t s = be32(net.ip), r = be32(t->rip);
    memcpy(ph, &s, 4); memcpy(ph + 4, &r, 4); ph[8] = 0; ph[9] = 6; ph[10] = (hl + n) >> 8; ph[11] = (uint8_t)(hl + n);
    h->sum = be16(csum_fin(csum_add(csum_add(0, ph, 12), b, hl + n)));
    ip_send(t->rip, 6, b, hl + n);
}
static void tcp_kill(struct tcb *t, int err) {
    void (*cb)(void *, int) = t->on_close; void *c = t->ctx;
    t->state = T_FREE;
    if (cb) cb(c, err);
}
static int tcp_connect(uint32_t ip, uint16_t port, void (*op)(void *), void (*da)(void *, const uint8_t *, int), void (*cl)(void *, int), void *ctx) {
    static uint16_t lp = 40000;
    for (int i = 0; i < 4; i++) if (tcbs[i].state == T_FREE) {
        struct tcb *t = &tcbs[i]; memset(t, 0, sizeof *t);
        t->rip = ip; t->rport = port; t->lport = lp++; if (lp > 48000) lp = 40000;
        t->snd_una = 0x1000 + (uint32_t)NOW() * 977; t->snd_nxt = t->snd_una + 1;
        t->on_open = op; t->on_data = da; t->on_close = cl; t->ctx = ctx;
        t->state = T_SYN; t->un_flags = F_SYN; t->un_len = 0; t->rto_at = NOW() + 100; t->tries = 0;
        tcp_xmit(t, t->snd_una, F_SYN, 0, 0);
        return i;
    }
    return -1;
}
static void tcp_pump(struct tcb *t) {                        /* put the next queued chunk on the wire */
    if (t->state != T_EST || t->un_len || t->un_flags || !t->sq_len) return;
    int n = t->sq_len > MSS ? MSS : t->sq_len;
    memcpy(t->un, t->sq, n); t->un_len = n; t->un_flags = F_PSH | F_ACK; t->rto_at = NOW() + 100; t->tries = 0;
    memmove(t->sq, t->sq + n, t->sq_len - n); t->sq_len -= n;
    tcp_xmit(t, t->snd_nxt, F_PSH | F_ACK, t->un, n);
    t->snd_nxt += n;
}
static int tcp_send(int h, const uint8_t *d, int n) {          /* queue data; returns how much was accepted */
    struct tcb *t = &tcbs[h];
    if (t->state != T_EST) return 0;
    int room = (int)sizeof t->sq - t->sq_len; if (n > room) n = room;
    memcpy(t->sq + t->sq_len, d, n); t->sq_len += n;
    tcp_pump(t);
    return n;
}
static void tcp_finish(struct tcb *t) {                       /* send our FIN when nothing else is in flight */
    if (t->un_len || t->sq_len || (t->un_flags & F_FIN)) { t->want_close = 1; return; }
    t->un_flags = F_FIN | F_ACK; t->un_len = 0; t->rto_at = NOW() + 100; t->tries = 0;
    tcp_xmit(t, t->snd_nxt, F_FIN | F_ACK, 0, 0); t->snd_nxt++;
    t->state = t->state == T_CLOSEW ? T_LAST : T_FIN1;
}
static void tcp_close(int h) { if (tcbs[h].state == T_EST || tcbs[h].state == T_CLOSEW) tcp_finish(&tcbs[h]); }

static void tcp_rx(uint32_t src, const uint8_t *d, int n) {
    if (n < 20) return;
    const struct tcph *h = (const void *)d;
    int hl = (h->off >> 4) * 4; if (hl < 20 || hl > n) return;
    uint16_t sp = be16(h->sp), dp = be16(h->dp); uint32_t seq = be32(h->seq), ack = be32(h->ack);
    const uint8_t *pl = d + hl; int pn = n - hl; int fl = h->flags;
    for (int i = 0; i < 4; i++) {
        struct tcb *t = &tcbs[i];
        if (t->state == T_FREE || t->rip != src || t->rport != sp || t->lport != dp) continue;
        if (fl & F_RST) { tcp_kill(t, 1); return; }
        if (t->state == T_SYN) {
            if ((fl & (F_SYN | F_ACK)) == (F_SYN | F_ACK) && ack == t->snd_nxt) {
                t->rcv_nxt = seq + 1; t->snd_una = ack; t->un_flags = 0; t->state = T_EST;
                tcp_xmit(t, t->snd_nxt, F_ACK, 0, 0);
                if (t->on_open) t->on_open(t->ctx);
            }
            return;
        }
        if ((fl & F_ACK) && (int32_t)(ack - t->snd_una) > 0 && (int32_t)(ack - t->snd_nxt) <= 0) {      /* new data acknowledged */
            t->snd_una = ack;
            if (ack == t->snd_nxt) {
                int wasfin = t->un_flags & F_FIN;
                t->un_len = 0; t->un_flags = 0;
                if (wasfin) { if (t->state == T_LAST) { tcp_kill(t, 0); return; } t->state = T_FIN2; }
                else if (t->sq_len) tcp_pump(t);
                else if (t->want_close) { t->want_close = 0; tcp_finish(t); }
            }
        }
        int fin = fl & F_FIN;
        if (pn > 0 || fin) {
            if (seq == t->rcv_nxt) {
                if (pn > 0) { t->rcv_nxt += pn; if (t->on_data) t->on_data(t->ctx, pl, pn); if (t->state == T_FREE) return; }
                if (fin) {
                    t->rcv_nxt++;
                    tcp_xmit(t, t->snd_nxt, F_ACK, 0, 0);
                    if (t->state == T_FIN2 || t->state == T_FIN1) { tcp_kill(t, 0); return; }
                    t->state = T_CLOSEW; tcp_finish(t);                    /* peer is done: close our side too */
                    return;
                }
            }
            tcp_xmit(t, t->snd_nxt, F_ACK, 0, 0);                          /* ACK (or duplicate ACK for out-of-order data) */
        }
        return;
    }
    if (!(fl & F_RST)) {                                                   /* no such connection: refuse politely */
        struct tcb tmp; memset(&tmp, 0, sizeof tmp); tmp.rip = src; tmp.rport = sp; tmp.lport = dp;
        tmp.rcv_nxt = seq + (uint32_t)pn + ((fl & (F_SYN | F_FIN)) ? 1 : 0);
        tcp_xmit(&tmp, (fl & F_ACK) ? ack : 0, F_RST | F_ACK, 0, 0);
    }
}
static void tcp_tick(void) {
    for (int i = 0; i < 4; i++) {
        struct tcb *t = &tcbs[i];
        if (t->state == T_FREE || !(t->un_len || t->un_flags) || NOW() < t->rto_at) continue;
        if (++t->tries > 6) { tcp_kill(t, 2); continue; }
        t->rto_at = NOW() + 100 * (t->tries < 3 ? 1 : 2);
        if (t->state == T_SYN) tcp_xmit(t, t->snd_una, F_SYN, 0, 0);
        else if (t->un_flags & F_FIN) tcp_xmit(t, t->snd_nxt - 1, F_FIN | F_ACK, 0, 0);
        else tcp_xmit(t, t->snd_una, F_PSH | F_ACK, t->un, t->un_len);
    }
}

/* ---------- HTTP/1.0 client ---------- */
struct hjob {
    int used, tcp, redirects, https; char host[64], path[160]; uint16_t port; uint32_t ip; struct tls *tls;
    uint8_t *buf; size_t len, cap; http_cb cb; void *ctx; int done;
};
static struct hjob jobs[2];
static void h_fail(struct hjob *j, const char *why) { if (j->done) return; j->done = 1; tls_free(j->tls); j->tls = 0; http_cb cb = j->cb; void *c = j->ctx; kfree(j->buf); j->buf = 0; j->used = 0; cb(c, 0, 0, 0, why); }
static int parse_url(const char *u, struct hjob *j) {
    int tls = 0;
    if (!strncmp(u, "http://", 7)) u += 7;
    else if (!strncmp(u, "https://", 8)) { u += 8; tls = 1; }
    else return -1;
    int n = 0;
    while (*u && *u != '/' && *u != ':' && n < 63) j->host[n++] = *u++;
    j->host[n] = 0; j->port = tls ? 443 : 80; j->https = tls;
    if (*u == ':') { u++; unsigned p = 0; while (*u >= '0' && *u <= '9') p = p * 10 + (*u++ - '0'); if (!p || p > 65535) return -1; j->port = (uint16_t)p; }
    if (*u != '/' && *u) return -1;
    strncpy_(j->path, *u ? u : "/", 159);
    return n ? 0 : -1;
}
static void h_append(struct hjob *j, const uint8_t *d, int n);
static int tls_tx(void *c, const uint8_t *d, int n) { struct hjob *j = c; return tcp_send(j->tcp, d, n); }
static void tls_app(void *c, const uint8_t *d, int n) { h_append(c, d, n); }
static void h_request(struct hjob *j) {
    char r[400]; int o = 0;
    const char *parts[] = { "GET ", j->path, " HTTP/1.0\r\nHost: ", j->host, "\r\nUser-Agent: Lumen\r\nAccept: */*\r\nConnection: close\r\n\r\n" };
    for (int i = 0; i < 5; i++) { int l = (int)strlen(parts[i]); if (o + l < (int)sizeof r) { memcpy(r + o, parts[i], l); o += l; } }
    if (j->tls) tls_send(j->tls, (const uint8_t *)r, o); else tcp_send(j->tcp, (const uint8_t *)r, o);
}
static void tls_state(void *c, int ok, const char *why) {
    struct hjob *j = c;
    if (ok) h_request(j);
    else { char m[100] = "TLS: "; strncpy_(m + 5, why ? why : "handshake failed", 90); h_fail(j, m); }
}
static void h_open(void *c) {
    struct hjob *j = c;
    if (!j->https) { h_request(j); return; }
    j->tls = tls_new(j->host, tls_tx, tls_app, tls_state, j);
    if (!j->tls) { h_fail(j, "out of memory"); return; }
    tls_start(j->tls);
}
static void h_append(struct hjob *j, const uint8_t *d, int n) {
    if (j->len + n + 1 > j->cap) {
        size_t nc = (j->cap ? j->cap * 2 : 8192); while (nc < j->len + (size_t)n + 1) nc *= 2;
        if (nc > (6u << 20)) { return; }
        uint8_t *b = kmalloc(nc); if (!b) return;
        if (j->buf) { memcpy(b, j->buf, j->len); kfree(j->buf); }
        j->buf = b; j->cap = nc;
    }
    memcpy(j->buf + j->len, d, n); j->len += n;
}
static void h_data(void *c, const uint8_t *d, int n) {
    struct hjob *j = c;
    if (j->tls) tls_rx(j->tls, d, n); else h_append(j, d, n);
}
static int find_hdr_end(const uint8_t *b, size_t n) { for (size_t i = 0; i + 3 < n; i++) if (b[i] == '\r' && b[i + 1] == '\n' && b[i + 2] == '\r' && b[i + 3] == '\n') return (int)i + 4; return -1; }
static void h_close(void *c, int err);
static void h_start(struct hjob *j);
static void h_resolved(void *c, uint32_t ip) {
    struct hjob *j = c;
    if (!ip) { h_fail(j, "cannot resolve host name"); return; }
    j->ip = ip;
    j->tcp = tcp_connect(ip, j->port, h_open, h_data, h_close, j);
    if (j->tcp < 0) h_fail(j, "too many connections");
}
static void h_start(struct hjob *j) { j->len = 0; j->done = 0; net_resolve(j->host, h_resolved, j); }
static void h_close(void *c, int err) {
    struct hjob *j = c;
    if (j->done) return;
    if (!j->buf || j->len < 12) { h_fail(j, err ? "connection failed" : "empty reply"); return; }
    j->buf[j->len] = 0;
    int he = find_hdr_end(j->buf, j->len);
    if (he < 0 || strncmp((char *)j->buf, "HTTP/", 5)) { h_fail(j, "not an HTTP reply"); return; }
    int status = 0; const char *p = (char *)j->buf; while (*p && *p != ' ') p++;
    while (*p == ' ') p++;
    while (*p >= '0' && *p <= '9') status = status * 10 + (*p++ - '0');
    if (status >= 300 && status < 400 && j->redirects < 4) {                              /* follow redirects */
        const char *l = strstr((char *)j->buf, "\r\nLocation: ");
        if (!l) l = strstr((char *)j->buf, "\r\nlocation: ");
        if (l && l < (char *)j->buf + he) {
            l += 12; char url[220]; int n = 0; while (l[n] && l[n] != '\r' && n < 219) { url[n] = l[n]; n++; } url[n] = 0;
            struct hjob nj = *j;
            int r = url[0] == '/' ? 0 : parse_url(url, &nj);
            if (url[0] == '/') strncpy_(nj.path, url, 159);
            if (r == 0) { j->redirects++; strcpy(j->host, nj.host); j->port = nj.port; j->https = nj.https; strcpy(j->path, nj.path); tls_free(j->tls); j->tls = 0; h_start(j); return; }
        }
    }
    /* de-chunk if needed */
    uint8_t *body = j->buf + he; size_t bl = j->len - he;
    const char *te = strstr((char *)j->buf, "ransfer-Encoding: chunked");
    if (te && te < (char *)j->buf + he) {
        size_t o = 0, i = 0;
        while (i < bl) {
            size_t cs = 0; while (i < bl && ((body[i] >= '0' && body[i] <= '9') || (body[i] >= 'a' && body[i] <= 'f') || (body[i] >= 'A' && body[i] <= 'F')))
                { cs = cs * 16 + (body[i] <= '9' ? body[i] - '0' : (body[i] | 32) - 'a' + 10); i++; }
            while (i < bl && body[i] != '\n') i++;
            i++;
            if (!cs || i + cs > bl) break;
            memmove(body + o, body + i, cs); o += cs; i += cs + 2;
        }
        bl = o;
    }
    j->done = 1; tls_free(j->tls); j->tls = 0; http_cb cb = j->cb; void *cx = j->ctx;
    cb(cx, status, body, bl, 0);
    kfree(j->buf); j->buf = 0; j->used = 0;
}
int http_get(const char *url, http_cb cb, void *ctx) {
    if (!have_nic || !net.configured) { cb(ctx, 0, 0, 0, "network is not configured"); return 0; }
    for (int i = 0; i < 2; i++) if (!jobs[i].used) {
        struct hjob *j = &jobs[i]; memset(j, 0, sizeof *j);
        int r = parse_url(url, j);
        if (r) { cb(ctx, 0, 0, 0, "bad URL (use http://host/path or https://host/path)"); return 0; }
        j->used = 1; j->cb = cb; j->ctx = ctx;
        h_start(j);
        return 0;
    }
    cb(ctx, 0, 0, 0, "too many downloads running");
    return 0;
}

/* ---------- receive path + glue ---------- */
static void rx_frame(const uint8_t *f, int len) {
    if (len < (int)sizeof(struct eth)) return;
    const struct eth *e = (const void *)f;
    uint16_t type = be16(e->type);
    const uint8_t *p = f + sizeof *e; int n = len - (int)sizeof *e;
    if (type == 0x0806 && n >= (int)sizeof(struct arp)) {
        const struct arp *a = (const void *)p;
        if (be16(a->op) == 1 && net.ip && be32(a->tpa) == net.ip) { arp_learn(be32(a->spa), a->sha); send_arp(2, be32(a->spa), a->sha); }
        else if (be16(a->op) == 2) arp_learn(be32(a->spa), a->sha);
    } else if (type == 0x0800 && n >= 20) {
        const struct ip4h *h = (const void *)p;
        int hl = (h->vihl & 15) * 4, tl = be16(h->len);
        if ((h->vihl >> 4) != 4 || hl < 20 || tl > n || tl < hl || (be16(h->frag) & 0x3FFF)) return;
        uint32_t dst = be32(h->dst), src = be32(h->src);
        if (net.ip && dst != net.ip && dst != 0xFFFFFFFFu && dst != (net.ip | ~net.mask)) return;
        if (!net.ip && h->proto != 17) return;
        const uint8_t *pl = p + hl; int pn = tl - hl;
        if (h->proto == 1) icmp_rx(src, pl, pn);
        else if (h->proto == 6) tcp_rx(src, pl, pn);
        else if (h->proto == 17 && pn >= 8) {
            const struct udph *u = (const void *)pl; uint16_t dp = be16(u->dp);
            int ul = be16(u->len); if (ul < 8 || ul > pn) return;
            for (int i = 0; i < 6; i++) if (usock[i].port == dp && usock[i].cb) { usock[i].cb(src, be16(u->sp), pl + 8, ul - 8); break; }
        }
    }
}
int net_init(void) {
    have_nic = nic_init();
    if (!have_nic) return 0;
    serial_puts("lumen: nic: "); serial_puts(nic_name()); serial_puts("\n");
    net_dhcp_restart();
    return 1;
}
void net_poll(void) {
    if (!have_nic) return;
    nic_poll(rx_frame);
    if (pend_len && NOW() - pend_at >= 100) { pend_at = NOW(); if (++pend_len > 0) send_arp(1, pend_ip, BCAST); pend_len--; }
    dhcp_tick(); dns_tick(); tcp_tick(); ping_tick(); tls_reap();
}
int net_up(void) { return have_nic && nic_link(); }
void net_status(say_fn say) {
    char l[160], a[16];
    if (!have_nic) { say("no supported network card (e1000 / RTL8139)\n"); return; }
    strcpy(l, nic_name()); strcpy(l + strlen(l), "  link "); strcpy(l + strlen(l), nic_link() ? "up" : "DOWN");
    const uint8_t *m = nic_mac(); strcpy(l + strlen(l), "  mac ");
    for (int i = 0; i < 6; i++) { int o = (int)strlen(l); l[o] = "0123456789abcdef"[m[i] >> 4]; l[o + 1] = "0123456789abcdef"[m[i] & 15]; l[o + 2] = i < 5 ? ':' : 0; l[o + 3] = 0; }
    strcpy(l + strlen(l), "\n"); say(l);
    if (!net.configured) { say("not configured (waiting for DHCP; try: dhcp)\n"); return; }
    ip_str(net.ip, a); strcpy(l, "ip "); strcpy(l + 3, a); ip_str(net.mask, a); strcpy(l + strlen(l), "  mask "); strcpy(l + strlen(l), a);
    ip_str(net.gw, a); strcpy(l + strlen(l), "  gateway "); strcpy(l + strlen(l), a); ip_str(net.dns, a); strcpy(l + strlen(l), "  dns "); strcpy(l + strlen(l), a); strcpy(l + strlen(l), "\n");
    say(l);
}
