#include "crypto.h"

/* ---------------- SHA-256 ---------------- */
static const uint32_t K[64] = {
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha_block(struct sha256 *c, const uint8_t *p) {
    uint32_t w[64], a, b, cc, d, e, f, g, h;
    for (int i = 0; i < 16; i++) w[i] = ((uint32_t)p[4*i] << 24) | ((uint32_t)p[4*i+1] << 16) | ((uint32_t)p[4*i+2] << 8) | p[4*i+3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i-15], 7) ^ ROR(w[i-15], 18) ^ (w[i-15] >> 3), s1 = ROR(w[i-2], 17) ^ ROR(w[i-2], 19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3]; e = c->h[4]; f = c->h[5]; g = c->h[6]; h = c->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25), ch = (e & f) ^ (~e & g), t1 = h + S1 + ch + K[i] + w[i];
        uint32_t S0 = ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22), mj = (a & b) ^ (a & cc) ^ (b & cc), t2 = S0 + mj;
        h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d; c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += h;
}
void sha256_init(struct sha256 *c) {
    static const uint32_t iv[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    for (int i = 0; i < 8; i++) c->h[i] = iv[i];
    c->len = 0; c->n = 0;
}
void sha256_update(struct sha256 *c, const void *d, size_t n) {
    const uint8_t *p = d; c->len += n;
    while (n) {
        uint32_t k = 64 - c->n; if (k > n) k = (uint32_t)n;
        for (uint32_t i = 0; i < k; i++) c->buf[c->n + i] = p[i];
        c->n += k; p += k; n -= k;
        if (c->n == 64) { sha_block(c, c->buf); c->n = 0; }
    }
}
void sha256_final(struct sha256 *c, uint8_t out[32]) {
    uint64_t bits = c->len * 8;
    uint8_t pad = 0x80; sha256_update(c, &pad, 1);
    pad = 0; while (c->n != 56) sha256_update(c, &pad, 1);
    uint8_t l[8]; for (int i = 0; i < 8; i++) l[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_update(c, l, 8);
    for (int i = 0; i < 8; i++) { out[4*i] = c->h[i] >> 24; out[4*i+1] = c->h[i] >> 16; out[4*i+2] = c->h[i] >> 8; out[4*i+3] = (uint8_t)c->h[i]; }
}
void hmac_sha256(const uint8_t *key, size_t kl, const uint8_t *msg, size_t ml, uint8_t out[32]) {
    uint8_t k[64] = { 0 }, ip[64], op[64], t[32]; struct sha256 c;
    if (kl > 64) { sha256_init(&c); sha256_update(&c, key, kl); sha256_final(&c, k); } else for (size_t i = 0; i < kl; i++) k[i] = key[i];
    for (int i = 0; i < 64; i++) { ip[i] = k[i] ^ 0x36; op[i] = k[i] ^ 0x5c; }
    sha256_init(&c); sha256_update(&c, ip, 64); sha256_update(&c, msg, ml); sha256_final(&c, t);
    sha256_init(&c); sha256_update(&c, op, 64); sha256_update(&c, t, 32); sha256_final(&c, out);
}
/* PRF(secret, label, seed) = P_SHA256(secret, label + seed) */
void tls12_prf(const uint8_t *s, size_t sl, const char *label, const uint8_t *seed, size_t seedl, uint8_t *out, size_t outl) {
    uint8_t ls[160], a[32], buf[32 + 160], t[32]; size_t ll = 0;
    while (label[ll]) { ls[ll] = (uint8_t)label[ll]; ll++; }
    for (size_t i = 0; i < seedl; i++) ls[ll + i] = seed[i];
    size_t n = ll + seedl;
    hmac_sha256(s, sl, ls, n, a);
    while (outl) {
        for (int i = 0; i < 32; i++) buf[i] = a[i];
        for (size_t i = 0; i < n; i++) buf[32 + i] = ls[i];
        hmac_sha256(s, sl, buf, 32 + n, t);
        size_t k = outl < 32 ? outl : 32;
        for (size_t i = 0; i < k; i++) out[i] = t[i];
        out += k; outl -= k;
        hmac_sha256(s, sl, a, 32, a);
    }
}

/* ---------------- AES-128 (encrypt only) ---------------- */
static uint8_t sbox[256]; static int sbox_ready;
#define ROL8(x, n) (uint8_t)(((x) << (n)) | ((x) >> (8 - (n))))
static void sbox_init(void) {
    uint8_t p = 1, q = 1;
    do {
        p = p ^ (uint8_t)(p << 1) ^ ((p & 0x80) ? 0x1B : 0);
        q ^= q << 1; q ^= q << 2; q ^= q << 4; if (q & 0x80) q ^= 0x09;
        sbox[p] = q ^ ROL8(q, 1) ^ ROL8(q, 2) ^ ROL8(q, 3) ^ ROL8(q, 4) ^ 0x63;
    } while (p != 1);
    sbox[0] = 0x63; sbox_ready = 1;
}
static inline uint8_t xt(uint8_t x) { return (uint8_t)((x << 1) ^ ((x & 0x80) ? 0x1B : 0)); }
void aes128_key(struct aes128 *a, const uint8_t key[16]) {
    if (!sbox_ready) sbox_init();
    uint8_t *w = a->rk, rc = 1;
    for (int i = 0; i < 16; i++) w[i] = key[i];
    for (int i = 16; i < 176; i += 4) {
        uint8_t t[4] = { w[i-4], w[i-3], w[i-2], w[i-1] };
        if (i % 16 == 0) { uint8_t u = t[0]; t[0] = sbox[t[1]] ^ rc; t[1] = sbox[t[2]]; t[2] = sbox[t[3]]; t[3] = sbox[u]; rc = xt(rc); }
        for (int j = 0; j < 4; j++) w[i + j] = w[i - 16 + j] ^ t[j];
    }
}
void aes128_encrypt(const struct aes128 *a, const uint8_t in[16], uint8_t out[16]) {
    uint8_t s[16], t[16];
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ a->rk[i];
    for (int r = 1; r <= 10; r++) {
        for (int i = 0; i < 16; i++) t[i] = sbox[s[i]];
        for (int c = 0; c < 4; c++) for (int rw = 0; rw < 4; rw++) s[4 * c + rw] = t[4 * ((c + rw) & 3) + rw];       /* ShiftRows */
        if (r < 10) for (int c = 0; c < 4; c++) {                                                                    /* MixColumns */
            uint8_t *x = &s[4 * c], a0 = x[0], a1 = x[1], a2 = x[2], a3 = x[3], all = a0 ^ a1 ^ a2 ^ a3;
            x[0] ^= all ^ xt(a0 ^ a1); x[1] ^= all ^ xt(a1 ^ a2); x[2] ^= all ^ xt(a2 ^ a3); x[3] ^= all ^ xt(a3 ^ a0);
        }
        for (int i = 0; i < 16; i++) s[i] ^= a->rk[16 * r + i];
    }
    for (int i = 0; i < 16; i++) out[i] = s[i];
}

/* ---------------- GCM ---------------- */
static void gmul(uint8_t x[16], const uint8_t h[16]) {      /* x = x * h in GF(2^128) */
    uint64_t zh = 0, zl = 0, vh = 0, vl = 0;
    for (int i = 0; i < 8; i++) { vh = (vh << 8) | h[i]; vl = (vl << 8) | h[8 + i]; }
    for (int i = 0; i < 128; i++) {
        if ((x[i >> 3] >> (7 - (i & 7))) & 1) { zh ^= vh; zl ^= vl; }
        uint64_t lsb = vl & 1;
        vl = (vl >> 1) | (vh << 63); vh >>= 1;
        if (lsb) vh ^= 0xE100000000000000ull;
    }
    for (int i = 0; i < 8; i++) { x[i] = (uint8_t)(zh >> (56 - 8 * i)); x[8 + i] = (uint8_t)(zl >> (56 - 8 * i)); }
}
void gcm_init(struct gcm *g, const uint8_t key[16]) {
    uint8_t z[16] = { 0 };
    aes128_key(&g->aes, key);
    aes128_encrypt(&g->aes, z, g->h);
}
static void ghash_upd(uint8_t y[16], const uint8_t *h, const uint8_t *d, size_t n) {
    while (n) { size_t k = n < 16 ? n : 16; for (size_t i = 0; i < k; i++) y[i] ^= d[i]; gmul(y, h); d += k; n -= k; }
}
static void gcm_ctr(const struct gcm *g, const uint8_t iv[12], uint8_t *data, size_t n) {
    uint8_t ctr[16], ks[16]; uint32_t c = 2;
    for (int i = 0; i < 12; i++) ctr[i] = iv[i];
    while (n) {
        ctr[12] = c >> 24; ctr[13] = c >> 16; ctr[14] = c >> 8; ctr[15] = (uint8_t)c; c++;
        aes128_encrypt(&g->aes, ctr, ks);
        size_t k = n < 16 ? n : 16; for (size_t i = 0; i < k; i++) data[i] ^= ks[i];
        data += k; n -= k;
    }
}
static void gcm_tag(const struct gcm *g, const uint8_t iv[12], const uint8_t *aad, size_t al, const uint8_t *ct, size_t n, uint8_t tag[16]) {
    uint8_t y[16] = { 0 }, l[16], j0[16], e[16];
    ghash_upd(y, g->h, aad, al); ghash_upd(y, g->h, ct, n);
    uint64_t ab = (uint64_t)al * 8, cb = (uint64_t)n * 8;
    for (int i = 0; i < 8; i++) { l[i] = (uint8_t)(ab >> (56 - 8 * i)); l[8 + i] = (uint8_t)(cb >> (56 - 8 * i)); }
    ghash_upd(y, g->h, l, 16);
    for (int i = 0; i < 12; i++) j0[i] = iv[i];
    j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;
    aes128_encrypt(&g->aes, j0, e);
    for (int i = 0; i < 16; i++) tag[i] = y[i] ^ e[i];
}
void gcm_seal(const struct gcm *g, const uint8_t iv[12], const uint8_t *aad, size_t al, uint8_t *d, size_t n, uint8_t tag[16]) {
    gcm_ctr(g, iv, d, n); gcm_tag(g, iv, aad, al, d, n, tag);
}
int gcm_open(const struct gcm *g, const uint8_t iv[12], const uint8_t *aad, size_t al, uint8_t *d, size_t n, const uint8_t tag[16]) {
    uint8_t t[16], diff = 0;
    gcm_tag(g, iv, aad, al, d, n, t);
    for (int i = 0; i < 16; i++) diff |= t[i] ^ tag[i];
    if (diff) return 0;
    gcm_ctr(g, iv, d, n);
    return 1;
}

/* ---------------- X25519 (TweetNaCl-style field arithmetic) ---------------- */
typedef int64_t gf[16];
const uint8_t x25519_base[32] = { 9 };
static void car(gf o) {
    for (int i = 0; i < 16; i++) {
        o[i] += (1LL << 16); int64_t c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c << 16;
    }
}
static void sel(gf p, gf q, int64_t b) { int64_t c = ~(b - 1); for (int i = 0; i < 16; i++) { int64_t t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; } }
static void pack(uint8_t *o, const gf n) {
    gf m, t; for (int i = 0; i < 16; i++) t[i] = n[i];
    car(t); car(t); car(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) { m[i] = t[i] - 0xffff - ((m[i-1] >> 16) & 1); m[i-1] &= 0xffff; }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int64_t b = (m[15] >> 16) & 1; m[14] &= 0xffff;
        sel(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) { o[2*i] = t[i] & 0xff; o[2*i+1] = (uint8_t)(t[i] >> 8); }
}
static void unpack(gf o, const uint8_t *n) { for (int i = 0; i < 16; i++) o[i] = n[2*i] + ((int64_t)n[2*i+1] << 8); o[15] &= 0x7fff; }
static void fa(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void fz(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
static void fm(gf o, const gf a, const gf b) {
    int64_t t[31]; for (int i = 0; i < 31; i++) t[i] = 0;
    for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    car(o); car(o);
}
static void fs(gf o, const gf a) { fm(o, a, a); }
static void finv(gf o, const gf in) {
    gf c; for (int a = 0; a < 16; a++) c[a] = in[a];
    for (int a = 253; a >= 0; a--) { fs(c, c); if (a != 2 && a != 4) fm(c, c, in); }
    for (int a = 0; a < 16; a++) o[a] = c[a];
}
void x25519(uint8_t q[32], const uint8_t n[32], const uint8_t p[32]) {
    static const gf c121665 = { 0xDB41, 1 };
    uint8_t z[32]; int64_t x[80]; gf a, b, c, d, e, f;
    for (int i = 0; i < 31; i++) z[i] = n[i];
    z[31] = (n[31] & 127) | 64; z[0] &= 248;
    unpack(x, p);
    for (int i = 0; i < 16; i++) { b[i] = x[i]; d[i] = a[i] = c[i] = 0; }
    a[0] = d[0] = 1;
    for (int i = 254; i >= 0; --i) {
        int64_t r = (z[i >> 3] >> (i & 7)) & 1;
        sel(a, b, r); sel(c, d, r);
        fa(e, a, c); fz(a, a, c); fa(c, b, d); fz(b, b, d);
        fs(d, e); fs(f, a); fm(a, c, a); fm(c, b, e);
        fa(e, a, c); fz(a, a, c); fs(b, a); fz(c, d, f);
        fm(a, c, c121665); fa(a, a, d); fm(c, c, a); fm(a, d, f); fm(d, b, x); fs(b, e);
        sel(a, b, r); sel(c, d, r);
    }
    for (int i = 0; i < 16; i++) { x[i + 16] = a[i]; x[i + 32] = c[i]; x[i + 48] = b[i]; x[i + 64] = d[i]; }
    finv(x + 32, x + 32); fm(x + 16, x + 16, x + 32);
    pack(q, x + 16);
}

/* ---------------- randomness: RDRAND when present, mixed with the TSC; hashed so no raw counter leaks ---------------- */
static uint32_t pool_ctr;
void rng_bytes(void *out, size_t n) {
    uint8_t *o = out;
    static uint8_t state[32]; static int seeded;
    while (n) {
        struct sha256 c; uint8_t blk[32], extra[40]; int k = 0;
        uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
        extra[k++] = lo; extra[k++] = lo >> 8; extra[k++] = lo >> 16; extra[k++] = lo >> 24; extra[k++] = hi;
        pool_ctr++; extra[k++] = pool_ctr; extra[k++] = pool_ctr >> 8; extra[k++] = pool_ctr >> 16;
#if defined(__i386__) || defined(__x86_64__)
        uint32_t a = 1, b = 0, cx = 0, dx = 0;
        __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(cx), "=d"(dx));
        if (cx & (1u << 30)) for (int t = 0; t < 4; t++) {
            unsigned long r = 0; unsigned char ok;
            __asm__ volatile("rdrand %0; setc %1" : "=r"(r), "=qm"(ok));
            if (ok) { for (int j = 0; j < 4 && k < 40; j++) extra[k++] = (uint8_t)(r >> (8 * j)); break; }
        }
#endif
        sha256_init(&c); sha256_update(&c, state, 32); sha256_update(&c, extra, k); sha256_final(&c, blk);
        for (int i = 0; i < 32; i++) state[i] ^= blk[i] ^ (uint8_t)seeded;
        seeded = 1;
        size_t m = n < 32 ? n : 32; for (size_t i = 0; i < m; i++) o[i] = blk[i];
        o += m; n -= m;
    }
}
