/* SPDX-License-Identifier: GPL-2.0 */
/* Ferry: the kernel's entropy pool. A driver process has none to feed: mixing device data in
 * changes nothing a driver or its files can observe. */
#ifndef FERRY_LINUX_RANDOM_H
#define FERRY_LINUX_RANDOM_H
#include <ferry/kernel.h>

static inline void add_device_randomness(const void *buf, size_t len)
{
    (void)buf;
    (void)len;
}

#endif
