#pragma once
#include <stdint.h>
#include <stddef.h>
/* TLS 1.2 client: ECDHE (X25519) + AES-128-GCM. The server's certificate is NOT validated (there is no trust store and no
 * RSA/ECDSA verification yet), so the connection is encrypted but a man-in-the-middle is not detected. */
struct tls;
typedef int  (*tls_tx_fn)(void *ctx, const uint8_t *d, int n);      /* send raw bytes on the TCP connection */
typedef void (*tls_app_fn)(void *ctx, const uint8_t *d, int n);     /* decrypted application data */
typedef void (*tls_state_fn)(void *ctx, int ok, const char *why);   /* ok=1: handshake finished; ok=0: failed (why) */
struct tls *tls_new(const char *host, tls_tx_fn tx, tls_app_fn app, tls_state_fn st, void *ctx);
void tls_start(struct tls *t);                                      /* send ClientHello */
void tls_rx(struct tls *t, const uint8_t *d, int n);                /* bytes from TCP */
int  tls_send(struct tls *t, const uint8_t *d, int n);              /* application data; 0 ok */
void tls_free(struct tls *t);
void tls_reap(void);                                                 /* main loop: release finished sessions */
