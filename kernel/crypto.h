#pragma once
#include <stdint.h>
#include <stddef.h>
/* Small, portable crypto for TLS 1.2 (TLS_ECDHE_*_WITH_AES_128_GCM_SHA256 with X25519). Not constant-time hardened: do not reuse for secrets that matter beyond a hobby OS. */
struct sha256 { uint32_t h[8]; uint64_t len; uint8_t buf[64]; uint32_t n; };
void sha256_init(struct sha256 *c);
void sha256_update(struct sha256 *c, const void *d, size_t n);
void sha256_final(struct sha256 *c, uint8_t out[32]);
void hmac_sha256(const uint8_t *key, size_t kl, const uint8_t *msg, size_t ml, uint8_t out[32]);
void tls12_prf(const uint8_t *secret, size_t sl, const char *label, const uint8_t *seed, size_t seedl, uint8_t *out, size_t outl);

struct aes128 { uint8_t rk[176]; };
void aes128_key(struct aes128 *a, const uint8_t key[16]);
void aes128_encrypt(const struct aes128 *a, const uint8_t in[16], uint8_t out[16]);
struct gcm { struct aes128 aes; uint8_t h[16]; };
void gcm_init(struct gcm *g, const uint8_t key[16]);
/* encrypt in place; writes 16-byte tag */
void gcm_seal(const struct gcm *g, const uint8_t iv[12], const uint8_t *aad, size_t al, uint8_t *data, size_t n, uint8_t tag[16]);
/* decrypt in place; returns 1 if the tag is valid */
int  gcm_open(const struct gcm *g, const uint8_t iv[12], const uint8_t *aad, size_t al, uint8_t *data, size_t n, const uint8_t tag[16]);

void x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]);
extern const uint8_t x25519_base[32];
void rng_bytes(void *out, size_t n);
