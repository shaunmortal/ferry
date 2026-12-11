/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Ferry: nvmem providers. Ferry has no nvmem core, so registering one fails the way it does on
 * a kernel built without CONFIG_NVMEM. bmp280-core registers one for the BMP580 only.
 */
#ifndef FERRY_LINUX_NVMEM_PROVIDER_H
#define FERRY_LINUX_NVMEM_PROVIDER_H
#include <ferry/kernel.h>

typedef int (*nvmem_reg_read_t)(void *priv, unsigned int offset, void *val, size_t bytes);
typedef int (*nvmem_reg_write_t)(void *priv, unsigned int offset, void *val, size_t bytes);

struct nvmem_device;

struct nvmem_config {
    struct device *dev;
    const char *name;
    int id;
    bool read_only;
    bool root_only;
    int word_size;
    int stride;
    int size;
    void *priv;
    nvmem_reg_read_t reg_read;
    nvmem_reg_write_t reg_write;
};

static inline struct nvmem_device *devm_nvmem_register(struct device *dev, const struct nvmem_config *config)
{
    (void)dev;
    (void)config;
    return ERR_PTR(-EOPNOTSUPP);
}

#endif
