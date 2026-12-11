/* SPDX-License-Identifier: GPL-2.0 */
/*
 * fchip: one simulated I2C chip, the same code on both sides of the comparison.
 * The Linux kernel module (linux/ferry_i2c.c) and the QNX bus driver (qnx/i2c-ferry.c) both
 * serve their bus from this model, so a Linux driver on Linux and the same driver on QNX
 * talk to the same chip, byte for byte.
 *
 * Two register layouts cover the chips in the set:
 *   FCHIP_BYTE  8-bit registers; the first byte written sets the pointer; reads and writes
 *               move the pointer on (most sensors; also command chips, where the command is
 *               the pointer and the result sits in the registers after it)
 *   FCHIP_WORD  16-bit registers sent MSB first; the pointer stays put (TI-style: LM75, TMP102)
 *   FCHIP_STUB  Linux's i2c-stub, as the SMBus calls it serves reach the bus: a 16-bit word per
 *               register; a byte read or write uses its low byte and moves the pointer on, a
 *               two-byte read or write is the word (low byte first), a longer one the low bytes of
 *               the registers from the pointer on. For the hwmon maintainer's module tests
 *               (tools/modtests.py), whose register images are i2c-stub's.
 * A state image is the whole register file: 256 bytes (BYTE) or 512 bytes, big-endian (WORD) or
 * little-endian (STUB).
 */
#ifndef FCHIP_H
#define FCHIP_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdint.h>
#endif

#define FCHIP_BYTE 0
#define FCHIP_WORD 1
#define FCHIP_STUB 2
#define FCHIP_STATE_MAX 512

struct fchip {
    uint8_t addr;
    uint8_t mode;
    uint8_t ptr;
    uint8_t reg[256];
    uint16_t word[256];
};

void fchip_init(struct fchip *c, uint8_t addr, uint8_t mode);
void fchip_write(struct fchip *c, const uint8_t *buf, unsigned len);
void fchip_read(struct fchip *c, uint8_t *buf, unsigned len);
unsigned fchip_state_size(const struct fchip *c);
void fchip_set_state(struct fchip *c, const uint8_t *img, unsigned len);
void fchip_get_state(const struct fchip *c, uint8_t *img, unsigned len);

#endif
