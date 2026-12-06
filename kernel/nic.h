#pragma once
#include <stdint.h>
/* Network card drivers (polled, no interrupts): Intel e1000 family and Realtek RTL8139. */
int  nic_init(void);                                  /* 1 = a card was found and started */
const char *nic_name(void);
const uint8_t *nic_mac(void);
int  nic_link(void);                                  /* link up? */
int  nic_send(const void *frame, int len);            /* 0 = queued */
void nic_poll(void (*rx)(const uint8_t *frame, int len));
