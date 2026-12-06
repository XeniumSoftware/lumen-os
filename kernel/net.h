#pragma once
#include <stdint.h>
#include <stddef.h>
/* Small IPv4 stack, polled from the main loop: ARP, ICMP echo, UDP, DHCP, DNS (A records), TCP client, HTTP/1.0 GET. */
#define IP4(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
struct netcfg { uint32_t ip, mask, gw, dns; int configured; };
extern struct netcfg net;
int  net_init(void);                                   /* find the NIC, start DHCP; 1 if a NIC exists */
void net_poll(void);                                   /* call often (every main loop pass) */
int  net_up(void);                                     /* NIC present and link up */
void net_dhcp_restart(void);
void ip_str(uint32_t ip, char *out);                   /* "a.b.c.d" (16 bytes) */
int  ip_parse(const char *s, uint32_t *ip);            /* dotted quad only; 1 = ok */

typedef void (*say_fn)(const char *line);              /* async output sink (the terminal) */
void net_ping(const char *host, say_fn say);           /* 4 echo requests, results via say() */
void net_resolve(const char *host, void (*cb)(void *ctx, uint32_t ip), void *ctx);   /* ip == 0: failed */

/* HTTP: status 0 = transport error (err explains); body is only valid during the callback */
typedef void (*http_cb)(void *ctx, int status, const uint8_t *body, size_t len, const char *err);
int  http_get(const char *url, http_cb cb, void *ctx);  /* 0 = started */
void net_status(say_fn say);                           /* ifconfig-style summary */
