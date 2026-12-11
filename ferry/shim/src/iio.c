// SPDX-License-Identifier: GPL-2.0-only
/*
 * Ferry: the IIO core's sysfs side. The name tables, value formatting, number parsing and
 * attribute naming are drivers/iio/industrialio-core.c of Linux v6.8, copied unchanged
 * between the markers; the rest is the same logic with the shim's attribute list. A device's
 * files appear at /sys/bus/iio/devices/iio:deviceN/, the path they have on Linux.
 */
#include <ferry/kernel.h>
#include <ferry/iio.h>

#define FERRY_IIO_ATTRS_MAX 256
/* include/linux/timex.h of Linux v6.8: a negative value is shifted towards zero, not with >>
 * towards minus infinity (Ferry had >>, which the IIO core's own KUnit test caught) */
#define shift_right(x, s) ({	\
	__typeof__(x) __x = (x);	\
	__typeof__(s) __s = (s);	\
	__x < 0 ? -(-__x >> __s) : __x >> __s;	\
})

/* ---- Linux v6.8 drivers/iio/industrialio-core.c ------------------------------------------ */
static const char * const iio_direction[] = {
	[0] = "in",
	[1] = "out",
};

static const char * const iio_chan_type_name_spec[] = {
	[IIO_VOLTAGE] = "voltage",
	[IIO_CURRENT] = "current",
	[IIO_POWER] = "power",
	[IIO_ACCEL] = "accel",
	[IIO_ANGL_VEL] = "anglvel",
	[IIO_MAGN] = "magn",
	[IIO_LIGHT] = "illuminance",
	[IIO_INTENSITY] = "intensity",
	[IIO_PROXIMITY] = "proximity",
	[IIO_TEMP] = "temp",
	[IIO_INCLI] = "incli",
	[IIO_ROT] = "rot",
	[IIO_ANGL] = "angl",
	[IIO_TIMESTAMP] = "timestamp",
	[IIO_CAPACITANCE] = "capacitance",
	[IIO_ALTVOLTAGE] = "altvoltage",
	[IIO_CCT] = "cct",
	[IIO_PRESSURE] = "pressure",
	[IIO_HUMIDITYRELATIVE] = "humidityrelative",
	[IIO_ACTIVITY] = "activity",
	[IIO_STEPS] = "steps",
	[IIO_ENERGY] = "energy",
	[IIO_DISTANCE] = "distance",
	[IIO_VELOCITY] = "velocity",
	[IIO_CONCENTRATION] = "concentration",
	[IIO_RESISTANCE] = "resistance",
	[IIO_PH] = "ph",
	[IIO_UVINDEX] = "uvindex",
	[IIO_ELECTRICALCONDUCTIVITY] = "electricalconductivity",
	[IIO_COUNT] = "count",
	[IIO_INDEX] = "index",
	[IIO_GRAVITY]  = "gravity",
	[IIO_POSITIONRELATIVE]  = "positionrelative",
	[IIO_PHASE] = "phase",
	[IIO_MASSCONCENTRATION] = "massconcentration",
	[IIO_DELTA_ANGL] = "deltaangl",
	[IIO_DELTA_VELOCITY] = "deltavelocity",
	[IIO_COLORTEMP] = "colortemp",
	[IIO_CHROMATICITY] = "chromaticity",
};

static const char * const iio_modifier_names[] = {
	[IIO_MOD_X] = "x",
	[IIO_MOD_Y] = "y",
	[IIO_MOD_Z] = "z",
	[IIO_MOD_X_AND_Y] = "x&y",
	[IIO_MOD_X_AND_Z] = "x&z",
	[IIO_MOD_Y_AND_Z] = "y&z",
	[IIO_MOD_X_AND_Y_AND_Z] = "x&y&z",
	[IIO_MOD_X_OR_Y] = "x|y",
	[IIO_MOD_X_OR_Z] = "x|z",
	[IIO_MOD_Y_OR_Z] = "y|z",
	[IIO_MOD_X_OR_Y_OR_Z] = "x|y|z",
	[IIO_MOD_ROOT_SUM_SQUARED_X_Y] = "sqrt(x^2+y^2)",
	[IIO_MOD_SUM_SQUARED_X_Y_Z] = "x^2+y^2+z^2",
	[IIO_MOD_LIGHT_BOTH] = "both",
	[IIO_MOD_LIGHT_IR] = "ir",
	[IIO_MOD_LIGHT_CLEAR] = "clear",
	[IIO_MOD_LIGHT_RED] = "red",
	[IIO_MOD_LIGHT_GREEN] = "green",
	[IIO_MOD_LIGHT_BLUE] = "blue",
	[IIO_MOD_LIGHT_UV] = "uv",
	[IIO_MOD_LIGHT_UVA] = "uva",
	[IIO_MOD_LIGHT_UVB] = "uvb",
	[IIO_MOD_LIGHT_DUV] = "duv",
	[IIO_MOD_QUATERNION] = "quaternion",
	[IIO_MOD_TEMP_AMBIENT] = "ambient",
	[IIO_MOD_TEMP_OBJECT] = "object",
	[IIO_MOD_NORTH_MAGN] = "from_north_magnetic",
	[IIO_MOD_NORTH_TRUE] = "from_north_true",
	[IIO_MOD_NORTH_MAGN_TILT_COMP] = "from_north_magnetic_tilt_comp",
	[IIO_MOD_NORTH_TRUE_TILT_COMP] = "from_north_true_tilt_comp",
	[IIO_MOD_RUNNING] = "running",
	[IIO_MOD_JOGGING] = "jogging",
	[IIO_MOD_WALKING] = "walking",
	[IIO_MOD_STILL] = "still",
	[IIO_MOD_ROOT_SUM_SQUARED_X_Y_Z] = "sqrt(x^2+y^2+z^2)",
	[IIO_MOD_I] = "i",
	[IIO_MOD_Q] = "q",
	[IIO_MOD_CO2] = "co2",
	[IIO_MOD_VOC] = "voc",
	[IIO_MOD_PM1] = "pm1",
	[IIO_MOD_PM2P5] = "pm2p5",
	[IIO_MOD_PM4] = "pm4",
	[IIO_MOD_PM10] = "pm10",
	[IIO_MOD_ETHANOL] = "ethanol",
	[IIO_MOD_H2] = "h2",
	[IIO_MOD_O2] = "o2",
	[IIO_MOD_LINEAR_X] = "linear_x",
	[IIO_MOD_LINEAR_Y] = "linear_y",
	[IIO_MOD_LINEAR_Z] = "linear_z",
	[IIO_MOD_PITCH] = "pitch",
	[IIO_MOD_YAW] = "yaw",
	[IIO_MOD_ROLL] = "roll",
};

/* relies on pairs of these shared then separate */
static const char * const iio_chan_info_postfix[] = {
	[IIO_CHAN_INFO_RAW] = "raw",
	[IIO_CHAN_INFO_PROCESSED] = "input",
	[IIO_CHAN_INFO_SCALE] = "scale",
	[IIO_CHAN_INFO_OFFSET] = "offset",
	[IIO_CHAN_INFO_CALIBSCALE] = "calibscale",
	[IIO_CHAN_INFO_CALIBBIAS] = "calibbias",
	[IIO_CHAN_INFO_PEAK] = "peak_raw",
	[IIO_CHAN_INFO_PEAK_SCALE] = "peak_scale",
	[IIO_CHAN_INFO_QUADRATURE_CORRECTION_RAW] = "quadrature_correction_raw",
	[IIO_CHAN_INFO_AVERAGE_RAW] = "mean_raw",
	[IIO_CHAN_INFO_LOW_PASS_FILTER_3DB_FREQUENCY]
	= "filter_low_pass_3db_frequency",
	[IIO_CHAN_INFO_HIGH_PASS_FILTER_3DB_FREQUENCY]
	= "filter_high_pass_3db_frequency",
	[IIO_CHAN_INFO_SAMP_FREQ] = "sampling_frequency",
	[IIO_CHAN_INFO_FREQUENCY] = "frequency",
	[IIO_CHAN_INFO_PHASE] = "phase",
	[IIO_CHAN_INFO_HARDWAREGAIN] = "hardwaregain",
	[IIO_CHAN_INFO_HYSTERESIS] = "hysteresis",
	[IIO_CHAN_INFO_HYSTERESIS_RELATIVE] = "hysteresis_relative",
	[IIO_CHAN_INFO_INT_TIME] = "integration_time",
	[IIO_CHAN_INFO_ENABLE] = "en",
	[IIO_CHAN_INFO_CALIBHEIGHT] = "calibheight",
	[IIO_CHAN_INFO_CALIBWEIGHT] = "calibweight",
	[IIO_CHAN_INFO_DEBOUNCE_COUNT] = "debounce_count",
	[IIO_CHAN_INFO_DEBOUNCE_TIME] = "debounce_time",
	[IIO_CHAN_INFO_CALIBEMISSIVITY] = "calibemissivity",
	[IIO_CHAN_INFO_OVERSAMPLING_RATIO] = "oversampling_ratio",
	[IIO_CHAN_INFO_THERMOCOUPLE_TYPE] = "thermocouple_type",
	[IIO_CHAN_INFO_CALIBAMBIENT] = "calibambient",
	[IIO_CHAN_INFO_ZEROPOINT] = "zeropoint",
	[IIO_CHAN_INFO_TROUGH] = "trough_raw",
};

static ssize_t __iio_format_value(char *buf, size_t offset, unsigned int type,
				  int size, const int *vals)
{
	int tmp0, tmp1;
	s64 tmp2;
	bool scale_db = false;

	switch (type) {
	case IIO_VAL_INT:
		return sysfs_emit_at(buf, offset, "%d", vals[0]);
	case IIO_VAL_INT_PLUS_MICRO_DB:
		scale_db = true;
		fallthrough;
	case IIO_VAL_INT_PLUS_MICRO:
		if (vals[1] < 0)
			return sysfs_emit_at(buf, offset, "-%d.%06u%s",
					     abs(vals[0]), -vals[1],
					     scale_db ? " dB" : "");
		else
			return sysfs_emit_at(buf, offset, "%d.%06u%s", vals[0],
					     vals[1], scale_db ? " dB" : "");
	case IIO_VAL_INT_PLUS_NANO:
		if (vals[1] < 0)
			return sysfs_emit_at(buf, offset, "-%d.%09u",
					     abs(vals[0]), -vals[1]);
		else
			return sysfs_emit_at(buf, offset, "%d.%09u", vals[0],
					     vals[1]);
	case IIO_VAL_FRACTIONAL:
		tmp2 = div_s64((s64)vals[0] * 1000000000LL, vals[1]);
		tmp1 = vals[1];
		tmp0 = (int)div_s64_rem(tmp2, 1000000000, &tmp1);
		if ((tmp2 < 0) && (tmp0 == 0))
			return sysfs_emit_at(buf, offset, "-0.%09u", abs(tmp1));
		else
			return sysfs_emit_at(buf, offset, "%d.%09u", tmp0,
					     abs(tmp1));
	case IIO_VAL_FRACTIONAL_LOG2:
		tmp2 = shift_right((s64)vals[0] * 1000000000LL, vals[1]);
		tmp0 = (int)div_s64_rem(tmp2, 1000000000LL, &tmp1);
		if (tmp0 == 0 && tmp2 < 0)
			return sysfs_emit_at(buf, offset, "-0.%09u", abs(tmp1));
		else
			return sysfs_emit_at(buf, offset, "%d.%09u", tmp0,
					     abs(tmp1));
	case IIO_VAL_INT_MULTIPLE:
	{
		int i;
		int l = 0;

		for (i = 0; i < size; ++i)
			l += sysfs_emit_at(buf, offset + l, "%d ", vals[i]);
		return l;
	}
	case IIO_VAL_CHAR:
		return sysfs_emit_at(buf, offset, "%c", (char)vals[0]);
	case IIO_VAL_INT_64:
		tmp2 = (s64)((((u64)vals[1]) << 32) | (u32)vals[0]);
		return sysfs_emit_at(buf, offset, "%lld", tmp2);
	default:
		return 0;
	}
}

/**
 * iio_format_value() - Formats a IIO value into its string representation
 * @buf:	The buffer to which the formatted value gets written
 *		which is assumed to be big enough (i.e. PAGE_SIZE).
 * @type:	One of the IIO_VAL_* constants. This decides how the val
 *		and val2 parameters are formatted.
 * @size:	Number of IIO value entries contained in vals
 * @vals:	Pointer to the values, exact meaning depends on the
 *		type parameter.
 *
 * Returns:
 * 0 by default, a negative number on failure or the total number of characters
 * written for a type that belongs to the IIO_VAL_* constant.
 */
ssize_t iio_format_value(char *buf, unsigned int type, int size, int *vals)
{
	ssize_t len;

	len = __iio_format_value(buf, 0, type, size, vals);
	if (len >= PAGE_SIZE - 1)
		return -EFBIG;

	return len + sysfs_emit_at(buf, len, "\n");
}
EXPORT_SYMBOL_GPL(iio_format_value);

static int __iio_str_to_fixpoint(const char *str, int fract_mult,
				 int *integer, int *fract, bool scale_db)
{
	int i = 0, f = 0;
	bool integer_part = true, negative = false;

	if (fract_mult == 0) {
		*fract = 0;

		return kstrtoint(str, 0, integer);
	}

	if (str[0] == '-') {
		negative = true;
		str++;
	} else if (str[0] == '+') {
		str++;
	}

	while (*str) {
		if ('0' <= *str && *str <= '9') {
			if (integer_part) {
				i = i * 10 + *str - '0';
			} else {
				f += fract_mult * (*str - '0');
				fract_mult /= 10;
			}
		} else if (*str == '\n') {
			if (*(str + 1) == '\0')
				break;
			return -EINVAL;
		} else if (!strncmp(str, " dB", sizeof(" dB") - 1) && scale_db) {
			/* Ignore the dB suffix */
			str += sizeof(" dB") - 1;
			continue;
		} else if (!strncmp(str, "dB", sizeof("dB") - 1) && scale_db) {
			/* Ignore the dB suffix */
			str += sizeof("dB") - 1;
			continue;
		} else if (*str == '.' && integer_part) {
			integer_part = false;
		} else {
			return -EINVAL;
		}
		str++;
	}

	if (negative) {
		if (i)
			i = -i;
		else
			f = -f;
	}

	*integer = i;
	*fract = f;

	return 0;
}

/**
 * iio_str_to_fixpoint() - Parse a fixed-point number from a string
 * @str: The string to parse
 * @fract_mult: Multiplier for the first decimal place, should be a power of 10
 * @integer: The integer part of the number
 * @fract: The fractional part of the number
 *
 * Returns:
 * 0 on success, or a negative error code if the string could not be parsed.
 */
int iio_str_to_fixpoint(const char *str, int fract_mult,
			int *integer, int *fract)
{
	return __iio_str_to_fixpoint(str, fract_mult, integer, fract, false);
}
/* ---- end of Linux v6.8 ------------------------------------------------------------------- */

struct ferry_iio_attrs {
    struct iio_dev_attr *a[FERRY_IIO_ATTRS_MAX];
    int n;
};

/*
 * Upstream c4ec8dedca96 (June 2024): a callback the driver does not have gives -EINVAL instead of a
 * call through NULL. The reference kernel carries it; -DFERRY_V68_AS_RELEASED builds the IIO core as
 * v6.8 shipped, without it (the fault-isolation demo).
 */
#ifdef FERRY_V68_AS_RELEASED
#define IIO_NEEDS(cb) do { } while (0)
#else
#define IIO_NEEDS(cb) do { if (!indio_dev->info->cb) return -EINVAL; } while (0)
#endif

static ssize_t iio_read_channel_info(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct iio_dev *indio_dev = dev_to_iio_dev(dev);
    struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);
    int vals[INDIO_MAX_RAW_ELEMENTS];
    int ret;
    int val_len = 2;

    if (indio_dev->info->read_raw_multi)
        ret = indio_dev->info->read_raw_multi(indio_dev, this_attr->c, INDIO_MAX_RAW_ELEMENTS,
                                              vals, &val_len, (long)this_attr->address);
    else {
        IIO_NEEDS(read_raw);
        ret = indio_dev->info->read_raw(indio_dev, this_attr->c, &vals[0], &vals[1], (long)this_attr->address);
    }
    if (ret < 0)
        return ret;
    return iio_format_value(buf, (unsigned int)ret, val_len, vals);
}

static ssize_t iio_format_list(char *buf, const int *vals, int type, int length, const char *prefix, const char *suffix)
{
    ssize_t len;
    int stride = type == IIO_VAL_INT ? 1 : 2;

    len = sysfs_emit(buf, "%s", prefix);
    for (int i = 0; i <= length - stride; i += stride) {
        if (i != 0) {
            len += sysfs_emit_at(buf, (int)len, " ");
            if (len >= PAGE_SIZE)
                return -EFBIG;
        }
        len += __iio_format_value(buf, (size_t)len, (unsigned int)type, stride, &vals[i]);
        if (len >= PAGE_SIZE)
            return -EFBIG;
    }
    len += sysfs_emit_at(buf, (int)len, "%s\n", suffix);
    return len;
}

static ssize_t iio_read_channel_info_avail(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct iio_dev *indio_dev = dev_to_iio_dev(dev);
    struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);
    const int *vals;
    int ret, length, type;

    IIO_NEEDS(read_avail);
    ret = indio_dev->info->read_avail(indio_dev, this_attr->c, &vals, &type, &length, (long)this_attr->address);
    if (ret < 0)
        return ret;
    switch (ret) {
    case IIO_AVAIL_LIST:
        return iio_format_list(buf, vals, type, length, "", "");
    case IIO_AVAIL_RANGE:
        return iio_format_list(buf, vals, type, type == IIO_VAL_INT ? 3 : 6, "[", "]");
    default:
        return -EINVAL;
    }
}

static ssize_t iio_write_channel_info(struct device *dev, struct device_attribute *attr, const char *buf, size_t len)
{
    struct iio_dev *indio_dev = dev_to_iio_dev(dev);
    struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);
    int ret, fract_mult = 100000;
    int integer, fract = 0;
    bool is_char = false;
    bool scale_db = false;

    if (!indio_dev->info->write_raw)
        return -EINVAL;
    if (indio_dev->info->write_raw_get_fmt)
        switch (indio_dev->info->write_raw_get_fmt(indio_dev, this_attr->c, (long)this_attr->address)) {
        case IIO_VAL_INT:
            fract_mult = 0;
            break;
        case IIO_VAL_INT_PLUS_MICRO_DB:
            scale_db = true;
            fallthrough;
        case IIO_VAL_INT_PLUS_MICRO:
            fract_mult = 100000;
            break;
        case IIO_VAL_INT_PLUS_NANO:
            fract_mult = 100000000;
            break;
        case IIO_VAL_CHAR:
            is_char = true;
            break;
        default:
            return -EINVAL;
        }
    if (is_char) {
        char ch;

        if (sscanf(buf, "%c", &ch) != 1)
            return -EINVAL;
        integer = ch;
    } else {
        ret = __iio_str_to_fixpoint(buf, fract_mult, &integer, &fract, scale_db);
        if (ret)
            return ret;
    }
    ret = indio_dev->info->write_raw(indio_dev, this_attr->c, integer, fract, (long)this_attr->address);
    if (ret)
        return ret;
    return (ssize_t)len;
}

static ssize_t iio_read_channel_label(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct iio_dev *indio_dev = dev_to_iio_dev(dev);
    struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);

    if (indio_dev->info->read_label)
        return indio_dev->info->read_label(indio_dev, this_attr->c, buf);
    if (this_attr->c->extend_name)
        return sysfs_emit(buf, "%s\n", this_attr->c->extend_name);
    return -EINVAL;
}

static ssize_t iio_read_channel_ext_info(struct device *dev, struct device_attribute *attr, char *buf)
{
    struct iio_dev *indio_dev = dev_to_iio_dev(dev);
    struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);
    const struct iio_chan_spec_ext_info *ext_info = &this_attr->c->ext_info[this_attr->address];

    return ext_info->read(indio_dev, ext_info->private, this_attr->c, buf);
}

static ssize_t iio_write_channel_ext_info(struct device *dev, struct device_attribute *attr, const char *buf, size_t len)
{
    struct iio_dev *indio_dev = dev_to_iio_dev(dev);
    struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);
    const struct iio_chan_spec_ext_info *ext_info = &this_attr->c->ext_info[this_attr->address];

    return ext_info->write(indio_dev, ext_info->private, this_attr->c, buf, len);
}

ssize_t iio_read_const_attr(struct device *dev, struct device_attribute *attr, char *buf)
{
    (void)dev;
    return sysfs_emit(buf, "%s\n", to_iio_const_attr(attr)->string);
}

typedef ssize_t (*ferry_show_t)(struct device *, struct device_attribute *, char *);
typedef ssize_t (*ferry_store_t)(struct device *, struct device_attribute *, const char *, size_t);

/* __iio_device_attr_init(): the attribute name, from the channel and how it is shared */
static char *iio_attr_name(const char *postfix, struct iio_chan_spec const *chan, enum iio_shared_by shared_by)
{
    char *full_postfix, *name = NULL;
    const char *dir = iio_direction[chan->output];
    const char *type = iio_chan_type_name_spec[chan->type];

    if (chan->modified && shared_by == IIO_SEPARATE) {
        if (chan->extend_name)
            full_postfix = kasprintf(GFP_KERNEL, "%s_%s_%s", iio_modifier_names[chan->channel2], chan->extend_name, postfix);
        else
            full_postfix = kasprintf(GFP_KERNEL, "%s_%s", iio_modifier_names[chan->channel2], postfix);
    } else if (chan->extend_name == NULL || shared_by != IIO_SEPARATE) {
        full_postfix = kstrdup(postfix, GFP_KERNEL);
    } else {
        full_postfix = kasprintf(GFP_KERNEL, "%s_%s", chan->extend_name, postfix);
    }
    if (!full_postfix)
        return NULL;
    switch (shared_by) {
    case IIO_SHARED_BY_ALL:
        name = kasprintf(GFP_KERNEL, "%s", full_postfix);
        break;
    case IIO_SHARED_BY_DIR:
        name = kasprintf(GFP_KERNEL, "%s_%s", dir, full_postfix);
        break;
    case IIO_SHARED_BY_TYPE:
        if (chan->differential)
            name = kasprintf(GFP_KERNEL, "%s_%s-%s_%s", dir, type, type, full_postfix);
        else
            name = kasprintf(GFP_KERNEL, "%s_%s_%s", dir, type, full_postfix);
        break;
    case IIO_SEPARATE:
        if (chan->differential && chan->indexed)
            name = kasprintf(GFP_KERNEL, "%s_%s%d-%s%d_%s", dir, type, chan->channel, type, chan->channel2, full_postfix);
        else if (chan->indexed)
            name = kasprintf(GFP_KERNEL, "%s_%s%d_%s", dir, type, chan->channel, full_postfix);
        else
            name = kasprintf(GFP_KERNEL, "%s_%s_%s", dir, type, full_postfix);
        break;
    }
    kfree(full_postfix);
    return name;
}

/* __iio_add_chan_devattr(): -EBUSY if the name is already there */
static int iio_add_chan_devattr(struct ferry_iio_attrs *list, const char *postfix, struct iio_chan_spec const *chan,
                                ferry_show_t readfunc, ferry_store_t writefunc, u64 mask, enum iio_shared_by shared_by,
                                struct device *dev)
{
    struct iio_dev_attr *a;
    char *name;

    if (chan->differential && shared_by == IIO_SEPARATE && !chan->indexed)
        return -EINVAL;
    name = iio_attr_name(postfix, chan, shared_by);
    if (!name)
        return -ENOMEM;
    for (int i = 0; i < list->n; i++)
        if (strcmp(list->a[i]->dev_attr.attr.name, name) == 0) {
            if (shared_by == IIO_SEPARATE)
                dev_err(dev, "tried to double register : %s\n", name);
            kfree(name);
            return -EBUSY;
        }
    if (list->n == FERRY_IIO_ATTRS_MAX) {
        kfree(name);
        return -ENOSPC;
    }
    a = kzalloc(sizeof(*a), GFP_KERNEL);
    if (!a) {
        kfree(name);
        return -ENOMEM;
    }
    a->dev_attr.attr.name = name;
    a->dev_attr.attr.mode = (umode_t)((readfunc ? 0444 : 0) | (writefunc ? 0200 : 0));
    a->dev_attr.show = readfunc;
    a->dev_attr.store = writefunc;
    a->c = chan;
    a->address = mask;
    list->a[list->n++] = a;
    return 0;
}

static int iio_add_info_mask_type(struct ferry_iio_attrs *list, struct iio_dev *indio_dev, struct iio_chan_spec const *chan,
                                  enum iio_shared_by shared_by, long infomask, bool avail)
{
    int ret;

    for (int i = 0; i < (int)(sizeof(infomask) * 8); i++) {
        char postfix[64];

        if (!(infomask & (1L << i)))
            continue;
        if (i >= (int)ARRAY_SIZE(iio_chan_info_postfix))
            return -EINVAL;
        snprintf(postfix, sizeof(postfix), avail ? "%s_available" : "%s", iio_chan_info_postfix[i]);
        ret = iio_add_chan_devattr(list, postfix, chan, avail ? iio_read_channel_info_avail : iio_read_channel_info,
                                   avail ? NULL : iio_write_channel_info, (u64)i, shared_by, &indio_dev->dev);
        if (ret == -EBUSY && shared_by != IIO_SEPARATE)
            continue;
        if (ret < 0)
            return ret;
    }
    return 0;
}

/* iio_device_add_channel_sysfs() */
static int iio_add_channel_sysfs(struct ferry_iio_attrs *list, struct iio_dev *indio_dev, struct iio_chan_spec const *chan)
{
    const struct { enum iio_shared_by by; long mask; long avail; } kinds[] = {
        { IIO_SEPARATE, chan->info_mask_separate, chan->info_mask_separate_available },
        { IIO_SHARED_BY_TYPE, chan->info_mask_shared_by_type, chan->info_mask_shared_by_type_available },
        { IIO_SHARED_BY_DIR, chan->info_mask_shared_by_dir, chan->info_mask_shared_by_dir_available },
        { IIO_SHARED_BY_ALL, chan->info_mask_shared_by_all, chan->info_mask_shared_by_all_available },
    };
    int ret;

    if (chan->channel < 0)
        return 0;
    for (size_t k = 0; k < ARRAY_SIZE(kinds); k++) {
        ret = iio_add_info_mask_type(list, indio_dev, chan, kinds[k].by, kinds[k].mask, false);
        if (ret < 0)
            return ret;
        ret = iio_add_info_mask_type(list, indio_dev, chan, kinds[k].by, kinds[k].avail, true);
        if (ret < 0)
            return ret;
    }
    if (indio_dev->info->read_label || chan->extend_name) {
        ret = iio_add_chan_devattr(list, "label", chan, iio_read_channel_label, NULL, 0, IIO_SEPARATE, &indio_dev->dev);
        if (ret < 0)
            return ret;
    }
    for (unsigned int i = 0; chan->ext_info && chan->ext_info[i].name; i++) {
        const struct iio_chan_spec_ext_info *e = &chan->ext_info[i];

        ret = iio_add_chan_devattr(list, e->name, chan, e->read ? iio_read_channel_ext_info : NULL,
                                   e->write ? iio_write_channel_ext_info : NULL, i, e->shared, &indio_dev->dev);
        if (ret == -EBUSY && e->shared)
            continue;
        if (ret)
            return ret;
    }
    return 0;
}

static ssize_t name_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    (void)attr;
    return sysfs_emit(buf, "%s\n", dev_to_iio_dev(dev)->name);
}

static ssize_t label_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    (void)attr;
    return sysfs_emit(buf, "%s\n", dev_to_iio_dev(dev)->label);
}

static DEVICE_ATTR_RO(name);
static DEVICE_ATTR_RO(label);


/* ---- Linux v6.8 drivers/iio/industrialio-event.c ------------------------------------------ */
static const char * const iio_ev_type_text[] = {
	[IIO_EV_TYPE_THRESH] = "thresh",
	[IIO_EV_TYPE_MAG] = "mag",
	[IIO_EV_TYPE_ROC] = "roc",
	[IIO_EV_TYPE_THRESH_ADAPTIVE] = "thresh_adaptive",
	[IIO_EV_TYPE_MAG_ADAPTIVE] = "mag_adaptive",
	[IIO_EV_TYPE_CHANGE] = "change",
	[IIO_EV_TYPE_MAG_REFERENCED] = "mag_referenced",
	[IIO_EV_TYPE_GESTURE] = "gesture",
};

static const char * const iio_ev_dir_text[] = {
	[IIO_EV_DIR_EITHER] = "either",
	[IIO_EV_DIR_RISING] = "rising",
	[IIO_EV_DIR_FALLING] = "falling",
	[IIO_EV_DIR_SINGLETAP] = "singletap",
	[IIO_EV_DIR_DOUBLETAP] = "doubletap",
};

static const char * const iio_ev_info_text[] = {
	[IIO_EV_INFO_ENABLE] = "en",
	[IIO_EV_INFO_VALUE] = "value",
	[IIO_EV_INFO_HYSTERESIS] = "hysteresis",
	[IIO_EV_INFO_PERIOD] = "period",
	[IIO_EV_INFO_HIGH_PASS_FILTER_3DB] = "high_pass_filter_3db",
	[IIO_EV_INFO_LOW_PASS_FILTER_3DB] = "low_pass_filter_3db",
	[IIO_EV_INFO_TIMEOUT] = "timeout",
	[IIO_EV_INFO_RESET_TIMEOUT] = "reset_timeout",
	[IIO_EV_INFO_TAP2_MIN_DELAY] = "tap2_min_delay",
	[IIO_EV_INFO_RUNNING_PERIOD] = "runningperiod",
	[IIO_EV_INFO_RUNNING_COUNT] = "runningcount",
};

static enum iio_event_direction iio_ev_attr_dir(struct iio_dev_attr *attr)
{
	return attr->c->event_spec[attr->address & 0xffff].dir;
}

static enum iio_event_type iio_ev_attr_type(struct iio_dev_attr *attr)
{
	return attr->c->event_spec[attr->address & 0xffff].type;
}

static enum iio_event_info iio_ev_attr_info(struct iio_dev_attr *attr)
{
	return (attr->address >> 16) & 0xffff;
}

static ssize_t iio_ev_state_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf,
				  size_t len)
{
	struct iio_dev *indio_dev = dev_to_iio_dev(dev);
	struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);
	int ret;
	bool val;

	ret = kstrtobool(buf, &val);
	if (ret < 0)
		return ret;

	IIO_NEEDS(write_event_config);

	ret = indio_dev->info->write_event_config(indio_dev,
		this_attr->c, iio_ev_attr_type(this_attr),
		iio_ev_attr_dir(this_attr), val);

	return (ret < 0) ? ret : len;
}

static ssize_t iio_ev_state_show(struct device *dev,
				 struct device_attribute *attr,
				 char *buf)
{
	struct iio_dev *indio_dev = dev_to_iio_dev(dev);
	struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);
	int val;

	IIO_NEEDS(read_event_config);

	val = indio_dev->info->read_event_config(indio_dev,
		this_attr->c, iio_ev_attr_type(this_attr),
		iio_ev_attr_dir(this_attr));
	if (val < 0)
		return val;
	else
		return sysfs_emit(buf, "%d\n", val);
}

static ssize_t iio_ev_value_show(struct device *dev,
				 struct device_attribute *attr,
				 char *buf)
{
	struct iio_dev *indio_dev = dev_to_iio_dev(dev);
	struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);
	int val, val2, val_arr[2];
	int ret;

	IIO_NEEDS(read_event_value);

	ret = indio_dev->info->read_event_value(indio_dev,
		this_attr->c, iio_ev_attr_type(this_attr),
		iio_ev_attr_dir(this_attr), iio_ev_attr_info(this_attr),
		&val, &val2);
	if (ret < 0)
		return ret;
	val_arr[0] = val;
	val_arr[1] = val2;
	return iio_format_value(buf, ret, 2, val_arr);
}

static ssize_t iio_ev_value_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf,
				  size_t len)
{
	struct iio_dev *indio_dev = dev_to_iio_dev(dev);
	struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);
	int val, val2;
	int ret;

	if (!indio_dev->info->write_event_value)
		return -EINVAL;

	ret = iio_str_to_fixpoint(buf, 100000, &val, &val2);
	if (ret)
		return ret;
	ret = indio_dev->info->write_event_value(indio_dev,
		this_attr->c, iio_ev_attr_type(this_attr),
		iio_ev_attr_dir(this_attr), iio_ev_attr_info(this_attr),
		val, val2);
	if (ret < 0)
		return ret;

	return len;
}

static ssize_t iio_ev_label_show(struct device *dev,
				 struct device_attribute *attr,
				 char *buf)
{
	struct iio_dev *indio_dev = dev_to_iio_dev(dev);
	struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);

	if (indio_dev->info->read_event_label)
		return indio_dev->info->read_event_label(indio_dev,
				 this_attr->c, iio_ev_attr_type(this_attr),
				 iio_ev_attr_dir(this_attr), buf);

	return -EINVAL;
}
/* ---- end of Linux v6.8 --------------------------------------------------------------------- */

/* iio_device_add_event(): one file per bit of the mask, named <type>_<dir>_<info> */
static int iio_add_event(struct ferry_iio_attrs *list, struct iio_dev *indio_dev, const struct iio_chan_spec *chan,
                         unsigned int spec_index, enum iio_event_type type, enum iio_event_direction dir,
                         enum iio_shared_by shared_by, unsigned long mask)
{
    for (unsigned int i = 0; i < sizeof(mask) * 8; i++) {
        char postfix[96];
        int ret;

        if (!(mask & (1UL << i)))
            continue;
        if (i >= ARRAY_SIZE(iio_ev_info_text))
            return -EINVAL;
        if (dir != IIO_EV_DIR_NONE)
            snprintf(postfix, sizeof(postfix), "%s_%s_%s", iio_ev_type_text[type], iio_ev_dir_text[dir], iio_ev_info_text[i]);
        else
            snprintf(postfix, sizeof(postfix), "%s_%s", iio_ev_type_text[type], iio_ev_info_text[i]);
        ret = iio_add_chan_devattr(list, postfix, chan,
                                   i == IIO_EV_INFO_ENABLE ? iio_ev_state_show : iio_ev_value_show,
                                   i == IIO_EV_INFO_ENABLE ? iio_ev_state_store : iio_ev_value_store,
                                   ((u64)i << 16) | spec_index, shared_by, &indio_dev->dev);
        if (ret == -EBUSY && shared_by != IIO_SEPARATE)
            continue;
        if (ret)
            return ret;
    }
    return 0;
}

/* iio_device_add_event_sysfs() and iio_device_add_event_label() */
static int iio_add_event_sysfs(struct ferry_iio_attrs *list, struct iio_dev *indio_dev, struct iio_chan_spec const *chan)
{
    for (unsigned int i = 0; i < chan->num_event_specs; i++) {
        const struct iio_event_spec *ev = &chan->event_spec[i];
        const struct { enum iio_shared_by by; unsigned long mask; } kinds[] = {
            { IIO_SEPARATE, ev->mask_separate }, { IIO_SHARED_BY_TYPE, ev->mask_shared_by_type },
            { IIO_SHARED_BY_DIR, ev->mask_shared_by_dir }, { IIO_SHARED_BY_ALL, ev->mask_shared_by_all },
        };
        int ret;

        for (size_t k = 0; k < ARRAY_SIZE(kinds); k++) {
            ret = iio_add_event(list, indio_dev, chan, i, ev->type, ev->dir, kinds[k].by, kinds[k].mask);
            if (ret < 0)
                return ret;
        }
        if (indio_dev->info->read_event_label) {
            char postfix[96];

            if (ev->dir != IIO_EV_DIR_NONE)
                snprintf(postfix, sizeof(postfix), "%s_%s_label", iio_ev_type_text[ev->type], iio_ev_dir_text[ev->dir]);
            else
                snprintf(postfix, sizeof(postfix), "%s_label", iio_ev_type_text[ev->type]);
            ret = iio_add_chan_devattr(list, postfix, chan, iio_ev_label_show, NULL, i, IIO_SEPARATE, &indio_dev->dev);
            if (ret < 0)
                return ret;
        }
    }
    return 0;
}

/* iio_device_register_eventset(): the events/ directory, when there is anything to put in it */
static int iio_register_events(struct iio_dev *indio_dev, const char *dir)
{
    struct ferry_iio_attrs *list;
    char sub[96];
    bool any = indio_dev->info->event_attrs != NULL;
    int ret = 0;

    for (int i = 0; i < indio_dev->num_channels; i++)
        any |= indio_dev->channels[i].num_event_specs != 0;
    if (!any)
        return 0;
    list = kzalloc(sizeof(*list), GFP_KERNEL);
    if (!list)
        return -ENOMEM;
    for (int i = 0; ret == 0 && i < indio_dev->num_channels; i++)
        ret = iio_add_event_sysfs(list, indio_dev, &indio_dev->channels[i]);
    snprintf(sub, sizeof(sub), "%s/events", dir);
    if (ret == 0 && indio_dev->info->event_attrs) {
        const struct attribute_group plain = { .attrs = indio_dev->info->event_attrs->attrs };
        const struct attribute_group *groups[] = { &plain, NULL };

        ret = ferry_publish_groups(&indio_dev->dev, sub, groups);
    }
    for (int i = 0; ret == 0 && i < list->n; i++)
        ret = ferry_publish(&indio_dev->dev, sub, NULL, &list->a[i]->dev_attr, list->a[i]->dev_attr.attr.mode);
    return ret;
}

struct iio_dev *iio_device_alloc(struct device *parent, int sizeof_priv)
{
    size_t head = ALIGN(sizeof(struct iio_dev), (size_t)IIO_DMA_MINALIGN);
    struct iio_dev *indio_dev = aligned_alloc(IIO_DMA_MINALIGN, ALIGN(head + (size_t)sizeof_priv, (size_t)IIO_DMA_MINALIGN));

    if (!indio_dev)
        return NULL;
    memset(indio_dev, 0, head + (size_t)sizeof_priv);
    indio_dev->priv = (char *)indio_dev + head;
    indio_dev->dev.parent = parent;
    indio_dev->id = ferry_free_id("/sys/bus/iio/devices", "iio:device");
    if (indio_dev->id < 0) {
        free(indio_dev);
        return NULL;
    }
    snprintf(indio_dev->dev.name, sizeof(indio_dev->dev.name), "iio:device%d", indio_dev->id);
    return indio_dev;
}

struct iio_dev *devm_iio_device_alloc(struct device *parent, int sizeof_priv)
{
    return iio_device_alloc(parent, sizeof_priv);
}

int iio_device_register(struct iio_dev *indio_dev)
{
    struct ferry_iio_attrs *list;
    char dir[64];
    int ret = 0;

    if (!indio_dev->info)
        return -EINVAL;
    list = kzalloc(sizeof(*list), GFP_KERNEL);
    if (!list)
        return -ENOMEM;
    for (int i = 0; ret == 0 && i < indio_dev->num_channels; i++)
        ret = iio_add_channel_sysfs(list, indio_dev, &indio_dev->channels[i]);
    if (ret) {
        dev_err(indio_dev->dev.parent, "Failed to register sysfs interfaces\n");
        return ret;
    }
    snprintf(dir, sizeof(dir), "/sys/bus/iio/devices/%s", dev_name(&indio_dev->dev));
    indio_dev->dev.ferry_dir = strdup(dir);
    for (int i = 0; ret == 0 && i < list->n; i++)
        ret = ferry_publish(&indio_dev->dev, dir, NULL, &list->a[i]->dev_attr, list->a[i]->dev_attr.attr.mode);
    if (ret == 0 && indio_dev->info->attrs) {
        const struct attribute_group *groups[] = { indio_dev->info->attrs, NULL };

        ret = ferry_publish_groups(&indio_dev->dev, dir, groups);
    }
    if (ret == 0 && indio_dev->name)
        ret = ferry_publish(&indio_dev->dev, dir, NULL, &dev_attr_name, 0444);
    if (ret == 0 && indio_dev->label)
        ret = ferry_publish(&indio_dev->dev, dir, NULL, &dev_attr_label, 0444);
    if (ret == 0)
        ret = iio_register_events(indio_dev, dir);
    /*
     * cdev_device_add() -> device_add() on the IIO bus -> __device_attach(): while it looks for
     * a driver for the new device, the driver core holds the parent awake (dd.c,
     * pm_runtime_get_sync(dev->parent) ... pm_runtime_put(dev->parent)), so a parent that
     * already enabled runtime PM is resumed here, inside probe.
     */
    if (ret == 0 && indio_dev->dev.parent) {
        pm_runtime_get_sync(indio_dev->dev.parent);
        pm_runtime_put(indio_dev->dev.parent);
    }
    return ret;
}

int devm_iio_device_register(struct device *dev, struct iio_dev *indio_dev)
{
    (void)dev;
    return iio_device_register(indio_dev);
}

/* ---- Linux v6.8 drivers/iio/industrialio-core.c: iio_enum_* ---- */
ssize_t iio_enum_available_read(struct iio_dev *indio_dev,
	uintptr_t priv, const struct iio_chan_spec *chan, char *buf)
{
	const struct iio_enum *e = (const struct iio_enum *)priv;
	unsigned int i;
	size_t len = 0;

	if (!e->num_items)
		return 0;

	for (i = 0; i < e->num_items; ++i) {
		if (!e->items[i])
			continue;
		len += sysfs_emit_at(buf, len, "%s ", e->items[i]);
	}

	/* replace last space with a newline */
	buf[len - 1] = '\n';

	return len;
}
EXPORT_SYMBOL_GPL(iio_enum_available_read);

ssize_t iio_enum_read(struct iio_dev *indio_dev,
	uintptr_t priv, const struct iio_chan_spec *chan, char *buf)
{
	const struct iio_enum *e = (const struct iio_enum *)priv;
	int i;

	if (!e->get)
		return -EINVAL;

	i = e->get(indio_dev, chan);
	if (i < 0)
		return i;
	if (i >= e->num_items || !e->items[i])
		return -EINVAL;

	return sysfs_emit(buf, "%s\n", e->items[i]);
}
EXPORT_SYMBOL_GPL(iio_enum_read);

ssize_t iio_enum_write(struct iio_dev *indio_dev,
	uintptr_t priv, const struct iio_chan_spec *chan, const char *buf,
	size_t len)
{
	const struct iio_enum *e = (const struct iio_enum *)priv;
	int ret;

	if (!e->set)
		return -EINVAL;

	ret = __sysfs_match_string(e->items, e->num_items, buf);
	if (ret < 0)
		return ret;

	ret = e->set(indio_dev, chan, ret);
	return ret ? ret : len;
}
EXPORT_SYMBOL_GPL(iio_enum_write);

/* Verbatim from Linux v6.8 drivers/iio/industrialio-core.c: the mounting matrix */
static const struct iio_mount_matrix iio_mount_idmatrix = {
	.rotation = {
		"1", "0", "0",
		"0", "1", "0",
		"0", "0", "1"
	}
};

static int iio_setup_mount_idmatrix(const struct device *dev,
				    struct iio_mount_matrix *matrix)
{
	*matrix = iio_mount_idmatrix;
	dev_info(dev, "mounting matrix not found: using identity...\n");
	return 0;
}

ssize_t iio_show_mount_matrix(struct iio_dev *indio_dev, uintptr_t priv,
			      const struct iio_chan_spec *chan, char *buf)
{
	const struct iio_mount_matrix *mtx;

	mtx = ((iio_get_mount_matrix_t *)priv)(indio_dev, chan);
	if (IS_ERR(mtx))
		return PTR_ERR(mtx);

	if (!mtx)
		mtx = &iio_mount_idmatrix;

	return sysfs_emit(buf, "%s, %s, %s; %s, %s, %s; %s, %s, %s\n",
			  mtx->rotation[0], mtx->rotation[1], mtx->rotation[2],
			  mtx->rotation[3], mtx->rotation[4], mtx->rotation[5],
			  mtx->rotation[6], mtx->rotation[7], mtx->rotation[8]);
}
EXPORT_SYMBOL_GPL(iio_show_mount_matrix);

/**
 * iio_read_mount_matrix() - retrieve iio device mounting matrix from
 *                           device "mount-matrix" property
 * @dev:	device the mounting matrix property is assigned to
 * @matrix:	where to store retrieved matrix
 *
 * If device is assigned no mounting matrix property, a default 3x3 identity
 * matrix will be filled in.
 *
 * Returns: 0 if success, or a negative error code on failure.
 */
int iio_read_mount_matrix(struct device *dev, struct iio_mount_matrix *matrix)
{
	size_t len = ARRAY_SIZE(iio_mount_idmatrix.rotation);
	int err;

	err = device_property_read_string_array(dev, "mount-matrix", matrix->rotation, len);
	if (err == len)
		return 0;

	if (err >= 0)
		/* Invalid number of matrix entries. */
		return -EINVAL;

	if (err != -EINVAL)
		/* Invalid matrix declaration format. */
		return err;

	/* Matrix was not declared at all: fallback to identity. */
	return iio_setup_mount_idmatrix(dev, matrix);
}
EXPORT_SYMBOL(iio_read_mount_matrix);
