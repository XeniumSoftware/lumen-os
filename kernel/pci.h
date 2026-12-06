#pragma once
#include <stdint.h>
struct pci_dev { uint8_t bus, dev, fn, cls, sub, irq; uint16_t vendor, device; uint32_t bar[6]; };
int  pci_scan(void);                                  /* enumerate bus 0..255; returns device count */
int  pci_count(void);
const struct pci_dev *pci_get(int i);
const struct pci_dev *pci_find(uint16_t vendor, uint16_t device);
uint32_t pci_read(const struct pci_dev *d, int off);
void pci_write(const struct pci_dev *d, int off, uint32_t v);
void pci_enable(const struct pci_dev *d);             /* memory + I/O space + bus mastering */
