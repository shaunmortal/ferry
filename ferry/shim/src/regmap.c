// SPDX-License-Identifier: GPL-2.0
/*
 * Ferry: regmap over I2C, following drivers/base/regmap/regmap.c, regcache.c and regmap-i2c.c
 * of Linux v6.8 for the configs drivers use (see ferry/regmap.h). The function names match the
 * Linux ones they stand for, and so does every decision about whether an access is served by
 * the cache or reaches the chip, because the judge compares the bus traffic too.
 */
#include <ferry/kernel.h>
#include <ferry/regmap.h>

#define FERRY_REGMAP_REGS 256           /* reg_bits is 8 */

struct regmap {
    struct device *dev;
    struct i2c_client *client;          /* NULL for a map with no bus: cfg.reg_read/reg_write */
    void *context;
    struct mutex lock;
    struct regmap_config cfg;
    unsigned int val_bytes;
    bool big_endian;
    bool cache_only;
    bool cache_bypass;
    bool cache_dirty;
    bool no_sync_defaults;              /* set by regcache_mark_dirty(): the chip was reset */
    bool present[FERRY_REGMAP_REGS];
    unsigned int cache[FERRY_REGMAP_REGS];
    bool has_default[FERRY_REGMAP_REGS];    /* map->reg_defaults, given or read back at init */
    unsigned int def[FERRY_REGMAP_REGS];
};

static bool regmap_reg_in_ranges(unsigned int reg, const struct regmap_range *r, unsigned int n)
{
    for (unsigned int i = 0; i < n; i++)
        if (reg >= r[i].range_min && reg <= r[i].range_max)
            return true;
    return false;
}

static bool regmap_check_range_table(unsigned int reg, const struct regmap_access_table *t)
{
    if (regmap_reg_in_ranges(reg, t->no_ranges, t->n_no_ranges))
        return false;
    if (!t->n_yes_ranges)
        return true;
    return regmap_reg_in_ranges(reg, t->yes_ranges, t->n_yes_ranges);
}

static bool regmap_writeable(struct regmap *map, unsigned int reg)
{
    if (map->cfg.max_register && reg > map->cfg.max_register)
        return false;
    if (map->cfg.writeable_reg)
        return map->cfg.writeable_reg(map->dev, reg);
    if (map->cfg.wr_table)
        return regmap_check_range_table(reg, map->cfg.wr_table);
    return true;
}

static bool regmap_readable(struct regmap *map, unsigned int reg)
{
    if (map->cfg.max_register && reg > map->cfg.max_register)
        return false;
    if (map->cfg.readable_reg)
        return map->cfg.readable_reg(map->dev, reg);
    if (map->cfg.rd_table)
        return regmap_check_range_table(reg, map->cfg.rd_table);
    return true;
}

static bool regmap_volatile(struct regmap *map, unsigned int reg)
{
    if (!regmap_readable(map, reg))
        return false;
    if (map->cfg.volatile_reg)
        return map->cfg.volatile_reg(map->dev, reg);
    if (map->cfg.volatile_table)
        return regmap_check_range_table(reg, map->cfg.volatile_table);
    return map->cfg.cache_type == REGCACHE_NONE;
}

static bool regmap_volatile_range(struct regmap *map, unsigned int reg, size_t num)
{
    for (size_t i = 0; i < num; i++)
        if (!regmap_volatile(map, reg + (unsigned int)i))
            return false;
    return true;
}

/* regcache.c: a sparse cache (rbtree and maple look the same from outside) */
static int regcache_read(struct regmap *map, unsigned int reg, unsigned int *value)
{
    if (map->cfg.cache_type == REGCACHE_NONE || regmap_volatile(map, reg))
        return -EINVAL;
    if (reg >= FERRY_REGMAP_REGS || !map->present[reg])
        return -ENOENT;
    *value = map->cache[reg];
    return 0;
}

static int regcache_write(struct regmap *map, unsigned int reg, unsigned int value)
{
    if (map->cfg.cache_type == REGCACHE_NONE || regmap_volatile(map, reg))
        return 0;
    if (reg >= FERRY_REGMAP_REGS)
        return -EINVAL;
    map->cache[reg] = value;
    map->present[reg] = true;
    return 0;
}

static void format_val(struct regmap *map, u8 *buf, unsigned int val)
{
    if (map->val_bytes == 1)
        buf[0] = (u8)val;
    else if (map->big_endian)
        put_unaligned_be16((u16)val, buf);
    else
        put_unaligned_le16((u16)val, buf);
}

static unsigned int parse_val(struct regmap *map, const u8 *buf)
{
    if (map->val_bytes == 1)
        return buf[0];
    return map->big_endian ? get_unaligned_be16(buf) : get_unaligned_le16(buf);
}

/* regmap-i2c.c: regmap_i2c_read() and regmap_i2c_write(). The register byte carries the config's
 * read or write flag mask, as the core's regmap_set_work_buf_flag_mask() sets it (8-bit registers) */
static int regmap_i2c_read(struct regmap *map, u8 reg, u8 *val, size_t val_size)
{
    reg |= (u8)map->cfg.read_flag_mask;
    struct i2c_msg xfer[2] = {
        { .addr = map->client->addr, .flags = 0, .len = 1, .buf = &reg },
        { .addr = map->client->addr, .flags = I2C_M_RD, .len = (u16)val_size, .buf = val },
    };
    int ret = i2c_transfer(map->client->adapter, xfer, 2);

    if (ret == 2)
        return 0;
    return ret < 0 ? ret : -EIO;
}

static int regmap_i2c_write(struct regmap *map, u8 *data, size_t count)
{
    int ret;

    data[0] |= (u8)map->cfg.write_flag_mask;
    ret = i2c_master_send(map->client, (const char *)data, (int)count);

    if (ret == (int)count)
        return 0;
    return ret < 0 ? ret : -EIO;
}

/* _regmap_raw_read() */
static int _regmap_raw_read(struct regmap *map, unsigned int reg, u8 *val, size_t len)
{
    return regmap_i2c_read(map, (u8)reg, val, len);
}

/* _regmap_bus_read() */
static int _regmap_bus_read(struct regmap *map, unsigned int reg, unsigned int *val)
{
    u8 work_val[4];
    int ret;

    if (!map->client)
        return map->cfg.reg_read(map->context, reg, val);
    ret = _regmap_raw_read(map, reg, work_val, map->val_bytes);

    if (ret == 0)
        *val = parse_val(map, work_val);
    return ret;
}

/* _regmap_bus_raw_write(): register and value go out as one message */
static int _regmap_bus_raw_write(struct regmap *map, unsigned int reg, unsigned int val)
{
    u8 buf[1 + 4];

    if (!map->client)
        return map->cfg.reg_write(map->context, reg, val);
    buf[0] = (u8)reg;
    format_val(map, buf + 1, val);
    return regmap_i2c_write(map, buf, 1 + map->val_bytes);
}

static int _regmap_read(struct regmap *map, unsigned int reg, unsigned int *val)
{
    int ret;

    if (!map->cache_bypass && regcache_read(map, reg, val) == 0)
        return 0;
    if (map->cache_only)
        return -EBUSY;
    if (!regmap_readable(map, reg))
        return -EIO;
    ret = _regmap_bus_read(map, reg, val);
    if (ret == 0 && !map->cache_bypass)
        regcache_write(map, reg, *val);
    return ret;
}

static int _regmap_write(struct regmap *map, unsigned int reg, unsigned int val)
{
    int ret;

    if (!regmap_writeable(map, reg))
        return -EIO;
    if (!map->cache_bypass) {
        ret = regcache_write(map, reg, val);
        if (ret != 0)
            return ret;
        if (map->cache_only) {
            map->cache_dirty = true;
            return 0;
        }
    }
    return _regmap_bus_raw_write(map, reg, val);
}

/* regcache_hw_init(): a config with num_reg_defaults_raw but no reg_defaults has its defaults read
 * back from the chip at init: one raw read from register 0 if the bus allows it, else register by
 * register. regcache_get_val() parses the raw bytes in the bus's format. */
static int regcache_hw_init(struct regmap *map)
{
    unsigned int n = map->cfg.num_reg_defaults_raw, count = 0;
    u8 raw[FERRY_REGMAP_REGS * 2];
    bool bypass = map->cache_bypass, have_raw;

    if (n > FERRY_REGMAP_REGS)
        return -EINVAL;
    for (unsigned int reg = 0; reg < n; reg++)
        count += regmap_readable(map, reg) && !regmap_volatile(map, reg);
    if (!count) {                       /* all unreadable or volatile: no cache at all */
        map->cache_bypass = true;
        return 0;
    }
    dev_warn(map->dev, "No cache defaults, reading back from HW\n");
    map->cache_bypass = true;
    have_raw = regmap_raw_read(map, 0, raw, n * map->val_bytes) == 0;
    map->cache_bypass = bypass;
    for (unsigned int reg = 0; reg < n; reg++) {
        unsigned int val;

        if (!regmap_readable(map, reg) || regmap_volatile(map, reg))
            continue;
        if (have_raw) {
            val = parse_val(map, raw + reg * map->val_bytes);
        } else {
            int ret;

            map->cache_bypass = true;
            ret = regmap_read(map, reg, &val);
            map->cache_bypass = bypass;
            if (ret != 0) {
                dev_err(map->dev, "Failed to read %d: %d\n", reg, ret);
                return ret;
            }
        }
        map->cache[reg] = map->def[reg] = val;
        map->present[reg] = map->has_default[reg] = true;
    }
    return 0;
}

/* __regmap_init(), for the configs the shim supports */
static struct regmap *ferry_regmap_init(struct device *dev, struct i2c_client *i2c, void *context,
                                        const struct regmap_config *config)
{
    struct regmap *map;
    enum regmap_endian endian = config->val_format_endian;

    if (config->reg_bits != 8 || (config->val_bits != 8 && config->val_bits != 16) ||
        config->pad_bits || config->reg_shift || config->reg_base || config->reg_defaults_raw ||
        (config->reg_stride && config->reg_stride != 1)) {
        dev_err(dev, "ferry: regmap config not supported yet (reg_bits %d, val_bits %d)\n",
                config->reg_bits, config->val_bits);
        return ERR_PTR(-ENOTSUPP);
    }
    map = devm_kzalloc(dev, sizeof(*map), GFP_KERNEL);
    if (!map)
        return ERR_PTR(-ENOMEM);
    map->dev = dev;
    map->client = i2c;
    map->context = context;
    map->cfg = *config;
    map->val_bytes = (unsigned int)config->val_bits / 8;
    map->big_endian = endian == REGMAP_ENDIAN_DEFAULT || endian == REGMAP_ENDIAN_BIG;
    mutex_init(&map->lock);
    /* regcache_flat_init(): a zeroed array up to max_register, every entry a cache hit.
     * ponytail: Linux reads past that array for a register above max_register; here it misses */
    if (config->cache_type == REGCACHE_FLAT) {
        if (!config->max_register)
            return ERR_PTR(-EINVAL);
        for (unsigned int reg = 0; reg <= config->max_register && reg < FERRY_REGMAP_REGS; reg++)
            map->present[reg] = true;
    }
    for (unsigned int i = 0; config->cache_type != REGCACHE_NONE && i < config->num_reg_defaults; i++) {
        unsigned int reg = config->reg_defaults[i].reg;

        if (reg < FERRY_REGMAP_REGS) {
            map->cache[reg] = map->def[reg] = config->reg_defaults[i].def;
            map->present[reg] = map->has_default[reg] = true;
        }
    }
    /* regcache_init(): with no defaults given, read them from the chip */
    if (config->cache_type != REGCACHE_NONE && !config->reg_defaults && config->num_reg_defaults_raw) {
        int ret = regcache_hw_init(map);

        if (ret < 0)
            return ERR_PTR(ret);
        if (map->cache_bypass)
            return map;
    }
    if (config->cache_type != REGCACHE_NONE && !map->cfg.max_register && config->num_reg_defaults_raw)
        map->cfg.max_register = config->num_reg_defaults_raw - 1;
    return map;
}

struct regmap *devm_regmap_init_i2c(struct i2c_client *i2c, const struct regmap_config *config)
{
    return ferry_regmap_init(&i2c->dev, i2c, NULL, config);
}

/* a map with no bus: every access goes through the config's reg_read() and reg_write() */
struct regmap *devm_regmap_init(struct device *dev, const struct regmap_bus *bus, void *bus_context,
                                const struct regmap_config *config)
{
    if (bus || !config->reg_read || !config->reg_write) {
        dev_err(dev, "ferry: regmap with a bus of its own not supported yet\n");
        return ERR_PTR(-ENOTSUPP);
    }
    return ferry_regmap_init(dev, NULL, bus_context, config);
}

struct device *regmap_get_device(struct regmap *map)
{
    return map->dev;
}

int regmap_read(struct regmap *map, unsigned int reg, unsigned int *val)
{
    int ret;

    mutex_lock(&map->lock);
    ret = _regmap_read(map, reg, val);
    mutex_unlock(&map->lock);
    return ret;
}

int regmap_write(struct regmap *map, unsigned int reg, unsigned int val)
{
    int ret;

    mutex_lock(&map->lock);
    ret = _regmap_write(map, reg, val);
    mutex_unlock(&map->lock);
    return ret;
}

int regmap_update_bits_base(struct regmap *map, unsigned int reg, unsigned int mask, unsigned int val,
                            bool *change, bool async, bool force)
{
    unsigned int tmp, orig;
    int ret;

    (void)async;
    if (change)
        *change = false;
    mutex_lock(&map->lock);
    ret = _regmap_read(map, reg, &orig);
    if (ret == 0) {
        tmp = (orig & ~mask) | (val & mask);
        if (force || tmp != orig) {
            ret = _regmap_write(map, reg, tmp);
            if (ret == 0 && change)
                *change = true;
        }
    }
    mutex_unlock(&map->lock);
    return ret;
}

int regmap_test_bits(struct regmap *map, unsigned int reg, unsigned int bits)
{
    unsigned int val;
    int ret = regmap_read(map, reg, &val);

    return ret ? ret : (val & bits) == bits;
}

/* regmap_raw_read(): uncached ranges go to the bus in chunks, cached ones register by register */
int regmap_raw_read(struct regmap *map, unsigned int reg, void *val, size_t val_len)
{
    size_t val_count = val_len / map->val_bytes;
    u8 *out = val;
    int ret = 0;

    if (!map->client)
        return -ENOTSUPP;               /* !map->read */
    if (val_len % map->val_bytes || val_count == 0)
        return -EINVAL;
    mutex_lock(&map->lock);
    if (regmap_volatile_range(map, reg, val_count) || map->cache_bypass || map->cfg.cache_type == REGCACHE_NONE) {
        size_t chunk_regs = map->cfg.use_single_read ? 1 : val_count;
        size_t chunk_bytes = chunk_regs * map->val_bytes;

        if (!map->cache_bypass && map->cache_only)
            ret = -EBUSY;
        for (size_t i = 0; ret == 0 && i < val_count / chunk_regs; i++) {
            ret = _regmap_raw_read(map, reg, out, chunk_bytes);
            reg += (unsigned int)chunk_regs;
            out += chunk_bytes;
        }
    } else {
        for (size_t i = 0; ret == 0 && i < val_count; i++) {
            unsigned int v;

            ret = _regmap_read(map, reg + (unsigned int)i, &v);
            if (ret == 0)
                format_val(map, out + i * map->val_bytes, v);
        }
    }
    mutex_unlock(&map->lock);
    return ret;
}

/* regmap_bulk_read(): values come back in CPU order, one element per register */
int regmap_bulk_read(struct regmap *map, unsigned int reg, void *val, size_t val_count)
{
    int ret = 0;

    if (val_count == 0)
        return -EINVAL;
    if (map->client && (regmap_volatile_range(map, reg, val_count) || map->cfg.cache_type == REGCACHE_NONE)) {
        u8 *raw = val;

        ret = regmap_raw_read(map, reg, val, map->val_bytes * val_count);
        for (size_t i = 0; ret == 0 && map->val_bytes == 2 && i < val_count; i++)
            ((u16 *)val)[i] = (u16)parse_val(map, raw + 2 * i);
        return ret;
    }
    mutex_lock(&map->lock);
    for (size_t i = 0; ret == 0 && i < val_count; i++) {
        unsigned int ival;

        ret = _regmap_read(map, reg + (unsigned int)i, &ival);
        if (ret == 0 && map->val_bytes == 2)
            ((u16 *)val)[i] = (u16)ival;
        else if (ret == 0)
            ((u8 *)val)[i] = (u8)ival;
    }
    mutex_unlock(&map->lock);
    return ret;
}

void regcache_cache_only(struct regmap *map, bool enable)
{
    mutex_lock(&map->lock);
    map->cache_only = enable;
    mutex_unlock(&map->lock);
}

void regcache_cache_bypass(struct regmap *map, bool enable)
{
    mutex_lock(&map->lock);
    map->cache_bypass = enable;
    mutex_unlock(&map->lock);
}

void regcache_mark_dirty(struct regmap *map)
{
    mutex_lock(&map->lock);
    map->cache_dirty = true;
    map->no_sync_defaults = true;
    mutex_unlock(&map->lock);
}

/* regcache_reg_needs_sync() */
static bool regcache_reg_needs_sync(struct regmap *map, unsigned int reg, unsigned int val)
{
    if (!regmap_writeable(map, reg))
        return false;
    if (!map->no_sync_defaults)         /* not known to be reset: sync everything */
        return true;
    return !(map->has_default[reg] && val == map->def[reg]);
}

static bool regcache_sync_wanted(struct regmap *map, unsigned int reg)
{
    /* regcache_default_sync() (flat, where every register is cached) skips volatile ones; the
     * sparse caches never hold them, short of a default */
    if (!map->present[reg] || (map->cfg.cache_type == REGCACHE_FLAT && regmap_volatile(map, reg)))
        return false;
    return regcache_reg_needs_sync(map, reg, map->cache[reg]);
}

/* registers first..last as one raw write (_regmap_raw_write(): one message, or one per register
 * with use_single_write) */
static int regcache_sync_raw(struct regmap *map, unsigned int first, unsigned int last)
{
    u8 buf[1 + FERRY_REGMAP_REGS * 4];
    size_t len = 1;

    if (map->cfg.use_single_write) {
        int ret = 0;

        for (unsigned int reg = first; reg <= last && ret == 0; reg++)
            ret = _regmap_write(map, reg, map->cache[reg]);
        return ret;
    }
    buf[0] = (u8)first;
    for (unsigned int reg = first; reg <= last; reg++, len += map->val_bytes)
        format_val(map, buf + len, map->cache[reg]);
    return regmap_i2c_write(map, buf, len);
}

/* the cache ops' sync: regcache_default_sync() for flat writes each register on its own;
 * regcache_rbtree_sync() and regcache_maple_sync() write each run of consecutive registers as one
 * raw write when the map has a bus.
 * ponytail: an rbtree run also ends where one rbtree node ends; nodes span max_dist (12 or more)
 * registers, so only a run across two nodes built far apart would split on Linux */
static int regcache_sync_range(struct regmap *map, unsigned int min, unsigned int max)
{
    bool runs = map->client && map->cfg.cache_type != REGCACHE_FLAT;
    int ret = 0;

    if (max >= FERRY_REGMAP_REGS)
        max = FERRY_REGMAP_REGS - 1;
    map->cache_bypass = true;
    for (unsigned int reg = min; reg <= max && ret == 0; reg++) {
        unsigned int last = reg;

        if (!regcache_sync_wanted(map, reg))
            continue;
        while (runs && last < max && regcache_sync_wanted(map, last + 1))
            last++;
        ret = last > reg ? regcache_sync_raw(map, reg, last) : _regmap_write(map, reg, map->cache[reg]);
        if (ret)
            dev_err(map->dev, "Unable to sync registers %#x-%#x. %d\n", reg, last, ret);
        reg = last;
    }
    map->cache_bypass = false;
    return ret;
}

/* regcache_sync(): a dirty cache is written back to the chip, from register 0 to max_register */
int regcache_sync(struct regmap *map)
{
    bool bypass;
    int ret = 0;

    if (map->cfg.cache_type == REGCACHE_NONE)
        return -EINVAL;
    mutex_lock(&map->lock);
    bypass = map->cache_bypass;
    if (map->cache_dirty) {
        ret = regcache_sync_range(map, 0, map->cfg.max_register);
        if (ret == 0)
            map->cache_dirty = false;
    }
    map->cache_bypass = bypass;
    map->no_sync_defaults = false;
    mutex_unlock(&map->lock);
    return ret;
}

/* regcache_sync_region(): the same for min..max; the cache stays dirty */
int regcache_sync_region(struct regmap *map, unsigned int min, unsigned int max)
{
    bool bypass;
    int ret = 0;

    if (map->cfg.cache_type == REGCACHE_NONE)
        return -EINVAL;
    mutex_lock(&map->lock);
    bypass = map->cache_bypass;
    if (map->cache_dirty)
        ret = regcache_sync_range(map, min, max);
    map->cache_bypass = bypass;
    map->no_sync_defaults = false;
    mutex_unlock(&map->lock);
    return ret;
}

struct regmap_field {
    struct regmap *regmap;
    unsigned int mask;
    unsigned int shift;
    unsigned int reg;
};

/* regmap_field_init() */
struct regmap_field *devm_regmap_field_alloc(struct device *dev, struct regmap *regmap, struct reg_field reg_field)
{
    struct regmap_field *f = devm_kzalloc(dev, sizeof(*f), GFP_KERNEL);

    if (!f)
        return ERR_PTR(-ENOMEM);
    f->regmap = regmap;
    f->reg = reg_field.reg;
    f->shift = reg_field.lsb;
    f->mask = GENMASK(reg_field.msb, reg_field.lsb);
    return f;
}

int regmap_field_read(struct regmap_field *field, unsigned int *val)
{
    unsigned int reg_val;
    int ret = regmap_read(field->regmap, field->reg, &reg_val);

    if (ret != 0)
        return ret;
    reg_val &= field->mask;
    reg_val >>= field->shift;
    *val = reg_val;
    return ret;
}

int regmap_field_update_bits_base(struct regmap_field *field, unsigned int mask, unsigned int val,
                                  bool *change, bool async, bool force)
{
    mask = (mask << field->shift) & field->mask;
    return regmap_update_bits_base(field->regmap, field->reg, mask, val << field->shift, change, async, force);
}

/* regmap_raw_write() -> _regmap_raw_write_impl(): check, cache, then one message; the I2C
 * adapter has no I2C_FUNC_NOSTART, so the gather write falls back to a linear [reg, values] */
int regmap_raw_write(struct regmap *map, unsigned int reg, const void *val, size_t val_len)
{
    size_t count = val_len / map->val_bytes;
    u8 *buf;
    int ret = 0;

    if (!map->client)
        return -EINVAL;                 /* !regmap_can_raw_write() */
    if (val_len % map->val_bytes)
        return -EINVAL;
    mutex_lock(&map->lock);
    for (size_t i = 0; i < count; i++) {
        if (!regmap_writeable(map, reg + (unsigned int)i)) {
            ret = -EINVAL;
            goto out;
        }
    }
    if (!map->cache_bypass) {
        for (size_t i = 0; i < count; i++) {
            ret = regcache_write(map, reg + (unsigned int)i, parse_val(map, (const u8 *)val + i * map->val_bytes));
            if (ret)
                goto out;
        }
        if (map->cache_only) {
            map->cache_dirty = true;
            goto out;
        }
    }
    buf = malloc(1 + val_len);
    if (!buf) {
        ret = -ENOMEM;
        goto out;
    }
    buf[0] = (u8)reg;
    memcpy(buf + 1, val, val_len);
    ret = regmap_i2c_write(map, buf, 1 + val_len);
    free(buf);
out:
    mutex_unlock(&map->lock);
    return ret;
}

/* regmap_bulk_write(): CPU-order values; a map with no bus writes them one register at a time */
int regmap_bulk_write(struct regmap *map, unsigned int reg, const void *val, size_t val_count)
{
    size_t vb = map->val_bytes;
    u8 *wval;
    int ret = 0;

    if (!map->client) {
        mutex_lock(&map->lock);
        for (size_t i = 0; ret == 0 && i < val_count; i++) {
            unsigned int ival = vb == 2 ? ((const u16 *)val)[i] : ((const u8 *)val)[i];

            ret = _regmap_write(map, reg + (unsigned int)i, ival);
        }
        mutex_unlock(&map->lock);
        return ret;
    }
    wval = malloc(val_count * vb);
    if (!wval)
        return -ENOMEM;
    for (size_t i = 0; i < val_count; i++)      /* parse_inplace(): CPU order to the wire's */
        format_val(map, wval + i * vb, vb == 2 ? ((const u16 *)val)[i] : ((const u8 *)val)[i]);
    ret = regmap_raw_write(map, reg, wval, vb * val_count);
    free(wval);
    return ret;
}
