// SPDX-License-Identifier: GPL-2.0
/* fchip: see fchip.h. No libc: this file is also built into a Linux kernel module. */
#include "fchip.h"

void fchip_init(struct fchip *c, uint8_t addr, uint8_t mode)
{
    unsigned i;
    c->addr = addr;
    c->mode = mode;
    c->ptr = 0;
    for (i = 0; i < 256; i++) {
        c->reg[i] = 0;
        c->word[i] = 0;
    }
}

void fchip_write(struct fchip *c, const uint8_t *buf, unsigned len)
{
    unsigned i;
    if (len == 0) {
        return;
    }
    c->ptr = buf[0];
    if (c->mode == FCHIP_STUB) {
        if (len == 2) {                 /* write byte data */
            c->word[c->ptr] = (uint16_t)((c->word[c->ptr] & 0xFF00) | buf[1]);
            c->ptr++;
        } else if (len == 3) {          /* write word data */
            c->word[c->ptr] = (uint16_t)(buf[2] << 8 | buf[1]);
        } else {                        /* I2C block write; len 1 only sets the pointer */
            for (i = 1; i < len; i++) {
                uint8_t r = (uint8_t)(c->ptr + i - 1);
                c->word[r] = (uint16_t)((c->word[r] & 0xFF00) | buf[i]);
            }
        }
        return;
    }
    if (c->mode == FCHIP_WORD) {
        if (len >= 3) {
            c->word[c->ptr] = (uint16_t)(buf[1] << 8 | buf[2]);
        }
        return;
    }
    for (i = 1; i < len; i++) {
        c->reg[c->ptr++] = buf[i];
    }
}

void fchip_read(struct fchip *c, uint8_t *buf, unsigned len)
{
    unsigned i;
    if (c->mode == FCHIP_STUB) {
        if (len == 1) {                 /* read byte (data): i2c-stub moves the pointer on */
            buf[0] = (uint8_t)(c->word[c->ptr++] & 0xFF);
        } else if (len == 2) {          /* read word data */
            buf[0] = (uint8_t)(c->word[c->ptr] & 0xFF);
            buf[1] = (uint8_t)(c->word[c->ptr] >> 8);
        } else {                        /* I2C block read */
            for (i = 0; i < len; i++) {
                buf[i] = (uint8_t)(c->word[(uint8_t)(c->ptr + i)] & 0xFF);
            }
        }
        return;
    }
    for (i = 0; i < len; i++) {
        if (c->mode == FCHIP_WORD) {
            buf[i] = (uint8_t)(i % 2 == 0 ? c->word[c->ptr] >> 8 : c->word[c->ptr] & 0xFF);
        } else {
            buf[i] = c->reg[c->ptr++];
        }
    }
}

unsigned fchip_state_size(const struct fchip *c)
{
    return c->mode == FCHIP_BYTE ? 256 : 512;
}

void fchip_set_state(struct fchip *c, const uint8_t *img, unsigned len)
{
    unsigned i;
    for (i = 0; i < 256; i++) {
        if (c->mode == FCHIP_WORD) {
            if (2 * i + 1 < len) {
                c->word[i] = (uint16_t)(img[2 * i] << 8 | img[2 * i + 1]);
            }
        } else if (c->mode == FCHIP_STUB) {
            if (2 * i + 1 < len) {
                c->word[i] = (uint16_t)(img[2 * i + 1] << 8 | img[2 * i]);
            }
        } else if (i < len) {
            c->reg[i] = img[i];
        }
    }
    c->ptr = 0;
}

void fchip_get_state(const struct fchip *c, uint8_t *img, unsigned len)
{
    unsigned i;
    for (i = 0; i < 256; i++) {
        if (c->mode == FCHIP_WORD) {
            if (2 * i + 1 < len) {
                img[2 * i] = (uint8_t)(c->word[i] >> 8);
                img[2 * i + 1] = (uint8_t)(c->word[i] & 0xFF);
            }
        } else if (c->mode == FCHIP_STUB) {
            if (2 * i + 1 < len) {
                img[2 * i] = (uint8_t)(c->word[i] & 0xFF);
                img[2 * i + 1] = (uint8_t)(c->word[i] >> 8);
            }
        } else if (i < len) {
            img[i] = c->reg[i];
        }
    }
}
