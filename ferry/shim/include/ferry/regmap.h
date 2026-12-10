/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Ferry: regmap over I2C, as include/linux/regmap.h of Linux v6.8 presents it, for the configs
 * the drivers use: 8-bit registers, 8- or 16-bit values (big-endian, the I2C default), no cache
 * or a sparse cache (RBTREE/MAPLE behave the same from outside: a register is cached once read
 * or written). shim/src/regmap.c follows drivers/base/regmap/regmap.c and regmap-i2c.c,
 * including which register accesses reach the bus.
 */
#ifndef FERRY_REGMAP_H
#define FERRY_REGMAP_H

#include <ferry/kernel.h>

enum regcache_type { REGCACHE_NONE, REGCACHE_RBTREE, REGCACHE_FLAT, REGCACHE_MAPLE };
enum regmap_endian { REGMAP_ENDIAN_DEFAULT = 0, REGMAP_ENDIAN_BIG, REGMAP_ENDIAN_LITTLE, REGMAP_ENDIAN_NATIVE };

struct reg_default { unsigned int reg; unsigned int def; };
struct regmap_range { unsigned int range_min; unsigned int range_max; };
#define regmap_reg_range(low, high) { .range_min = low, .range_max = high, }
struct regmap_access_table {
    const struct regmap_range *yes_ranges;
    unsigned int n_yes_ranges;
    const struct regmap_range *no_ranges;
    unsigned int n_no_ranges;
};

struct regmap_config {
    const char *name;
    int reg_bits;
    int reg_stride;
    int reg_shift;
    unsigned int reg_base;
    int pad_bits;
    int val_bits;
    bool (*writeable_reg)(struct device *dev, unsigned int reg);
    bool (*readable_reg)(struct device *dev, unsigned int reg);
    bool (*volatile_reg)(struct device *dev, unsigned int reg);
    bool (*precious_reg)(struct device *dev, unsigned int reg);
    bool (*writeable_noinc_reg)(struct device *dev, unsigned int reg);
    bool (*readable_noinc_reg)(struct device *dev, unsigned int reg);
    bool disable_locking;
    unsigned int max_register;
    const struct regmap_access_table *wr_table;
    const struct regmap_access_table *rd_table;
    const struct regmap_access_table *volatile_table;
    const struct regmap_access_table *precious_table;
    const struct reg_default *reg_defaults;
    unsigned int num_reg_defaults;
    enum regcache_type cache_type;
    const void *reg_defaults_raw;
    unsigned int num_reg_defaults_raw;
    unsigned long read_flag_mask;
    unsigned long write_flag_mask;
    bool zero_flag_mask;
    bool use_single_read;
    bool use_single_write;
    bool use_relaxed_mmio;
    bool can_multi_write;
    enum regmap_endian reg_format_endian;
    enum regmap_endian val_format_endian;
    bool use_hwlock;
    bool use_raw_spinlock;
    bool can_sleep;
    int (*reg_read)(void *context, unsigned int reg, unsigned int *val);    /* a map with no bus */
    int (*reg_write)(void *context, unsigned int reg, unsigned int val);
};

struct regmap;
struct i2c_client;
struct regmap *devm_regmap_init_i2c(struct i2c_client *i2c, const struct regmap_config *config);
#define regmap_init_i2c devm_regmap_init_i2c
struct regmap_bus;
struct regmap *devm_regmap_init(struct device *dev, const struct regmap_bus *bus, void *bus_context,
                                const struct regmap_config *config);
static inline void regmap_exit(struct regmap *map) { (void)map; }
struct device *regmap_get_device(struct regmap *map);
int regmap_read(struct regmap *map, unsigned int reg, unsigned int *val);
int regmap_write(struct regmap *map, unsigned int reg, unsigned int val);
int regmap_update_bits_base(struct regmap *map, unsigned int reg, unsigned int mask, unsigned int val,
                            bool *change, bool async, bool force);
int regmap_bulk_read(struct regmap *map, unsigned int reg, void *val, size_t val_count);
int regmap_bulk_write(struct regmap *map, unsigned int reg, const void *val, size_t val_count);
int regmap_raw_read(struct regmap *map, unsigned int reg, void *val, size_t val_len);
int regmap_raw_write(struct regmap *map, unsigned int reg, const void *val, size_t val_len);
int regmap_multi_reg_write(struct regmap *map, const struct reg_default *regs, int num_regs);
static inline int regmap_update_bits(struct regmap *map, unsigned int reg, unsigned int mask, unsigned int val)
{ return regmap_update_bits_base(map, reg, mask, val, NULL, false, false); }
static inline int regmap_update_bits_check(struct regmap *map, unsigned int reg, unsigned int mask, unsigned int val, bool *change)
{ return regmap_update_bits_base(map, reg, mask, val, change, false, false); }
static inline int regmap_write_bits(struct regmap *map, unsigned int reg, unsigned int mask, unsigned int val)
{ return regmap_update_bits_base(map, reg, mask, val, NULL, false, true); }
static inline int regmap_set_bits(struct regmap *map, unsigned int reg, unsigned int bits)
{ return regmap_update_bits_base(map, reg, bits, bits, NULL, false, false); }
static inline int regmap_clear_bits(struct regmap *map, unsigned int reg, unsigned int bits)
{ return regmap_update_bits_base(map, reg, bits, 0, NULL, false, false); }
int regmap_test_bits(struct regmap *map, unsigned int reg, unsigned int bits);
void regcache_cache_only(struct regmap *map, bool enable);
void regcache_cache_bypass(struct regmap *map, bool enable);
void regcache_mark_dirty(struct regmap *map);
int regcache_sync(struct regmap *map);
int regcache_drop_region(struct regmap *map, unsigned int min, unsigned int max);
int regcache_sync_region(struct regmap *map, unsigned int min, unsigned int max);

/* regmap fields (regmap.c in Linux v6.8): a bit range of one register */
struct reg_field {
    unsigned int reg;
    unsigned int lsb;
    unsigned int msb;
    unsigned int id_size;
    unsigned int id_offset;
};
#define REG_FIELD(_reg, _lsb, _msb) { .reg = _reg, .lsb = _lsb, .msb = _msb }
struct regmap_field;
struct regmap_field *devm_regmap_field_alloc(struct device *dev, struct regmap *regmap, struct reg_field reg_field);
int regmap_field_read(struct regmap_field *field, unsigned int *val);
int regmap_field_update_bits_base(struct regmap_field *field, unsigned int mask, unsigned int val,
                                  bool *change, bool async, bool force);
static inline int regmap_field_write(struct regmap_field *f, unsigned int val)
{ return regmap_field_update_bits_base(f, ~0u, val, NULL, false, false); }
static inline int regmap_field_force_write(struct regmap_field *f, unsigned int val)
{ return regmap_field_update_bits_base(f, ~0u, val, NULL, false, true); }
static inline int regmap_field_update_bits(struct regmap_field *f, unsigned int mask, unsigned int val)
{ return regmap_field_update_bits_base(f, mask, val, NULL, false, false); }
static inline int regmap_field_set_bits(struct regmap_field *f, unsigned int bits)
{ return regmap_field_update_bits_base(f, bits, bits, NULL, false, false); }
static inline int regmap_field_clear_bits(struct regmap_field *f, unsigned int bits)
{ return regmap_field_update_bits_base(f, bits, 0, NULL, false, false); }

#define regmap_read_poll_timeout(map, addr, val, cond, sleep_us, timeout_us) ({ \
    int __ret, __tmp; \
    __tmp = read_poll_timeout(regmap_read, __ret, __ret || (cond), sleep_us, timeout_us, false, (map), (addr), &(val)); \
    __ret ?: __tmp; })

#endif
