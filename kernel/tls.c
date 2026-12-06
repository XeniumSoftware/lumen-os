#include "tls.h"
#include "crypto.h"
#include "lib.h"

#define RBUF 18000
#define HBUF 24000
enum { S_HELLO, S_SH, S_WAIT_DONE, S_WAIT_FIN, S_OPEN, S_DEAD };
struct tls {
    int state, enc_tx, enc_rx, sig_ok;
    char host[64];
    uint8_t crand[32], srand[32], priv[32], spub[32], master[48];
    struct sha256 hs;
    struct gcm cw, sw; uint8_t civ[4], siv[4]; uint64_t cseq, sseq;
    uint8_t *rbuf; size_t rlen; uint8_t *hbuf; size_t hlen;
    tls_tx_fn tx; tls_app_fn app; tls_state_fn st; void *ctx;
};
static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static inline uint32_t rd24(const uint8_t *p) { return ((uint32_t)p[0] << 16) | (p[1] << 8) | p[2]; }

struct tls *tls_new(const char *host, tls_tx_fn tx, tls_app_fn app, tls_state_fn st, void *ctx) {
    struct tls *t = kmalloc(sizeof *t);
    if (!t) return 0;
    memset(t, 0, sizeof *t);
    t->rbuf = kmalloc(RBUF); t->hbuf = kmalloc(HBUF);
    if (!t->rbuf || !t->hbuf) { kfree(t->rbuf); kfree(t->hbuf); kfree(t); return 0; }
    strncpy_(t->host, host, 63);
    t->tx = tx; t->app = app; t->st = st; t->ctx = ctx;
    sha256_init(&t->hs);
    return t;
}
/* Freed memory is released from the main loop, never from inside one of this object's own callbacks. */
static struct tls *grave[6];
void tls_free(struct tls *t) {
    if (!t) return;
    t->state = S_DEAD;
    for (int i = 0; i < 6; i++) if (!grave[i]) { grave[i] = t; return; }
}
void tls_reap(void) {
    for (int i = 0; i < 6; i++) if (grave[i]) { struct tls *t = grave[i]; grave[i] = 0; kfree(t->rbuf); kfree(t->hbuf); memset(t, 0, sizeof *t); kfree(t); }
}
static void fail(struct tls *t, const char *why) { if (t->state == S_DEAD) return; t->state = S_DEAD; t->st(t->ctx, 0, why); }

/* ---- record layer ---- */
static void send_record(struct tls *t, int type, const uint8_t *d, int n) {
    uint8_t *r = kmalloc(n + 5 + 8 + 16 + 16);
    if (!r) { fail(t, "out of memory"); return; }
    r[0] = (uint8_t)type; r[1] = 3; r[2] = type == 22 && !t->enc_tx && t->state == S_HELLO ? 1 : 3;     /* ClientHello may say 1.0 */
    int len;
    if (!t->enc_tx) { memcpy(r + 5, d, n); len = n; }
    else {
        uint8_t iv[12], aad[13], seq[8];
        for (int i = 0; i < 8; i++) seq[i] = (uint8_t)(t->cseq >> (56 - 8 * i));
        memcpy(iv, t->civ, 4); memcpy(iv + 4, seq, 8);
        memcpy(aad, seq, 8); aad[8] = (uint8_t)type; aad[9] = 3; aad[10] = 3; aad[11] = (uint8_t)(n >> 8); aad[12] = (uint8_t)n;
        memcpy(r + 5, seq, 8); memcpy(r + 13, d, n);
        gcm_seal(&t->cw, iv, aad, 13, r + 13, n, r + 13 + n);
        len = 8 + n + 16; t->cseq++;
    }
    r[3] = (uint8_t)(len >> 8); r[4] = (uint8_t)len;
    if (t->tx(t->ctx, r, 5 + len) != 5 + len) fail(t, "send queue full");
    kfree(r);
}
static void send_hs(struct tls *t, const uint8_t *msg, int n) { sha256_update(&t->hs, msg, n); send_record(t, 22, msg, n); }

int tls_send(struct tls *t, const uint8_t *d, int n) {
    if (t->state != S_OPEN) return -1;
    while (n > 0) { int k = n > 1200 ? 1200 : n; send_record(t, 23, d, k); d += k; n -= k; }
    return t->state == S_OPEN ? 0 : -1;
}

void tls_start(struct tls *t) {
    uint8_t m[400]; int o = 0;
    rng_bytes(t->crand, 32); rng_bytes(t->priv, 32);
    x25519(t->spub, t->priv, x25519_base);                      /* (spub reused as scratch for our public key until the server replies) */
    m[o++] = 1; o += 3;                                         /* ClientHello, length patched below */
    m[o++] = 3; m[o++] = 3; memcpy(m + o, t->crand, 32); o += 32;
    m[o++] = 0;                                                 /* no session id */
    m[o++] = 0; m[o++] = 4; m[o++] = 0xC0; m[o++] = 0x2F; m[o++] = 0xC0; m[o++] = 0x2B;   /* ECDHE-RSA / ECDHE-ECDSA + AES128-GCM-SHA256 */
    m[o++] = 1; m[o++] = 0;                                     /* null compression */
    int ext = o; o += 2;
    int hl = (int)strlen(t->host), lit = 1;
    for (int i = 0; i < hl; i++) if (!((t->host[i] >= '0' && t->host[i] <= '9') || t->host[i] == '.')) lit = 0;
    if (!lit) {                                                  /* server_name (not allowed for IP literals) */
        m[o++] = 0; m[o++] = 0; m[o++] = 0; m[o++] = (uint8_t)(hl + 5); m[o++] = 0; m[o++] = (uint8_t)(hl + 3); m[o++] = 0; m[o++] = 0; m[o++] = (uint8_t)hl;
        memcpy(m + o, t->host, hl); o += hl;
    }
    m[o++] = 0; m[o++] = 0x0A; m[o++] = 0; m[o++] = 4; m[o++] = 0; m[o++] = 2; m[o++] = 0; m[o++] = 0x1D;                                           /* groups: x25519 */
    m[o++] = 0; m[o++] = 0x0B; m[o++] = 0; m[o++] = 2; m[o++] = 1; m[o++] = 0;                                                                     /* point formats */
    static const uint8_t sa[] = { 0, 0x0D, 0, 16, 0, 14, 8, 4, 4, 1, 4, 3, 8, 5, 5, 1, 8, 6, 6, 1 };                                               /* signature algorithms */
    memcpy(m + o, sa, sizeof sa); o += sizeof sa;
    m[o++] = 0xFF; m[o++] = 1; m[o++] = 0; m[o++] = 1; m[o++] = 0;                                                                                  /* renegotiation_info */
    m[ext] = (uint8_t)((o - ext - 2) >> 8); m[ext + 1] = (uint8_t)(o - ext - 2);
    m[1] = 0; m[2] = (uint8_t)((o - 4) >> 8); m[3] = (uint8_t)(o - 4);
    t->state = S_HELLO;
    send_hs(t, m, o);
    t->state = S_SH;
}

/* ---- handshake messages ---- */
static void do_key_exchange(struct tls *t) {
    uint8_t pre[32], pub[32], m[40], seed[64], kb[40], h[32], vd[12], fin[16];
    x25519(pub, t->priv, x25519_base);
    x25519(pre, t->priv, t->spub);
    m[0] = 16; m[1] = 0; m[2] = 0; m[3] = 33; m[4] = 32; memcpy(m + 5, pub, 32);
    send_hs(t, m, 37);
    memcpy(seed, t->crand, 32); memcpy(seed + 32, t->srand, 32);
    tls12_prf(pre, 32, "master secret", seed, 64, t->master, 48);
    memcpy(seed, t->srand, 32); memcpy(seed + 32, t->crand, 32);
    tls12_prf(t->master, 48, "key expansion", seed, 64, kb, 40);
    gcm_init(&t->cw, kb); gcm_init(&t->sw, kb + 16);
    memcpy(t->civ, kb + 32, 4); memcpy(t->siv, kb + 36, 4);
    memset(pre, 0, 32);
    uint8_t ccs = 1; send_record(t, 20, &ccs, 1);
    t->enc_tx = 1; t->cseq = 0;
    struct sha256 c = t->hs; sha256_final(&c, h);
    tls12_prf(t->master, 48, "client finished", h, 32, vd, 12);
    fin[0] = 20; fin[1] = 0; fin[2] = 0; fin[3] = 12; memcpy(fin + 4, vd, 12);
    send_hs(t, fin, 16);
    t->state = S_WAIT_FIN;
}
static void handle_hs(struct tls *t, int type, const uint8_t *b, int n, const uint8_t *whole, int wn) {
    if (type == 20 && t->state == S_WAIT_FIN) {                       /* server Finished: hash must not include this message */
        uint8_t h[32], vd[12]; struct sha256 c = t->hs; sha256_final(&c, h);
        tls12_prf(t->master, 48, "server finished", h, 32, vd, 12);
        uint8_t d = 0; if (n != 12) d = 1; else for (int i = 0; i < 12; i++) d |= vd[i] ^ b[i];
        if (d) { fail(t, "server Finished does not match"); return; }
        t->state = S_OPEN; t->st(t->ctx, 1, 0);
        return;
    }
    sha256_update(&t->hs, whole, wn);
    switch (type) {
    case 2: {                                                         /* ServerHello */
        if (n < 38 || t->state != S_SH) { fail(t, "unexpected ServerHello"); return; }
        if (rd16(b) != 0x0303) { fail(t, "server does not speak TLS 1.2"); return; }
        memcpy(t->srand, b + 2, 32);
        int sl = b[34]; if (35 + sl + 3 > n) { fail(t, "bad ServerHello"); return; }
        uint16_t cs = rd16(b + 35 + sl);
        if (cs != 0xC02F && cs != 0xC02B) { fail(t, "server picked an unsupported cipher suite"); return; }
        t->state = S_WAIT_DONE; break;
    }
    case 11: break;                                                   /* Certificate: not validated */
    case 12:                                                          /* ServerKeyExchange */
        if (n < 36 || b[0] != 3 || rd16(b + 1) != 0x001D || b[3] != 32) { fail(t, "server key exchange is not x25519"); return; }
        memcpy(t->spub, b + 4, 32); t->sig_ok = 1; break;
    case 14:                                                          /* ServerHelloDone */
        if (!t->sig_ok) { fail(t, "no key exchange from server"); return; }
        do_key_exchange(t); break;
    default: break;
    }
}
static void feed_hs(struct tls *t, const uint8_t *d, int n) {
    if (t->hlen + n > HBUF) { fail(t, "handshake message too large"); return; }
    memcpy(t->hbuf + t->hlen, d, n); t->hlen += n;
    while (t->hlen >= 4 && t->state != S_DEAD) {
        uint32_t ml = rd24(t->hbuf + 1);
        if (ml + 4 > HBUF) { fail(t, "handshake message too large"); return; }
        if (t->hlen < ml + 4) break;
        int type = t->hbuf[0];
        handle_hs(t, type, t->hbuf + 4, (int)ml, t->hbuf, (int)ml + 4);
        if (t->state == S_DEAD) return;
        t->hlen -= ml + 4; memmove(t->hbuf, t->hbuf + ml + 4, t->hlen);
    }
}

static void got_record(struct tls *t, int type, uint8_t *p, int n) {
    if (t->enc_rx && type != 20) {
        if (n < 24) { fail(t, "short encrypted record"); return; }
        uint8_t iv[12], aad[13], seq[8]; int pl = n - 24;
        for (int i = 0; i < 8; i++) seq[i] = (uint8_t)(t->sseq >> (56 - 8 * i));
        memcpy(iv, t->siv, 4); memcpy(iv + 4, p, 8);
        memcpy(aad, seq, 8); aad[8] = (uint8_t)type; aad[9] = 3; aad[10] = 3; aad[11] = (uint8_t)(pl >> 8); aad[12] = (uint8_t)pl;
        if (!gcm_open(&t->sw, iv, aad, 13, p + 8, pl, p + 8 + pl)) { fail(t, "bad record MAC (decryption failed)"); return; }
        t->sseq++; p += 8; n = pl;
    }
    switch (type) {
    case 20: t->enc_rx = 1; t->sseq = 0; break;
    case 21:
        if (n >= 2 && p[1] == 0) t->state = S_DEAD;
        else { static char am[40]; strcpy(am, "server sent TLS alert "); utoa_dec(n >= 2 ? p[1] : 0, am + strlen(am)); fail(t, am); }
        break;
    case 22: feed_hs(t, p, n); break;
    case 23: if (t->state == S_OPEN) t->app(t->ctx, p, n); break;
    default: break;
    }
}
void tls_rx(struct tls *t, const uint8_t *d, int n) {
    if (t->state == S_DEAD) return;
    if (t->rlen + n > RBUF) { fail(t, "record too large"); return; }
    memcpy(t->rbuf + t->rlen, d, n); t->rlen += n;
    while (t->rlen >= 5 && t->state != S_DEAD) {
        int len = rd16(t->rbuf + 3);
        if (len > RBUF - 5) { fail(t, "record too large"); return; }
        if (t->rlen < (size_t)len + 5) break;
        got_record(t, t->rbuf[0], t->rbuf + 5, len);
        if (t->state == S_DEAD) return;
        t->rlen -= len + 5; memmove(t->rbuf, t->rbuf + len + 5, t->rlen);
    }
}
