/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Ferry: the IIO core as a sensor driver sees it (include/linux/iio/{iio,sysfs,events,
 * buffer,trigger,...}.h of Linux v6.8, cut to what the drivers use). The channel attribute
 * files are made by shim/src/iio.c, which follows drivers/iio/industrialio-core.c.
 *
 * Not here yet: buffers and triggers (no interrupts on a new_device client; the setup calls
 * succeed and do nothing), and the events/ directory.
 */
#ifndef FERRY_IIO_H
#define FERRY_IIO_H

#include <ferry/kernel.h>
#include <linux/iio/types.h>

enum iio_shared_by { IIO_SEPARATE, IIO_SHARED_BY_TYPE, IIO_SHARED_BY_DIR, IIO_SHARED_BY_ALL };
enum iio_endian { IIO_CPU, IIO_BE, IIO_LE };

struct iio_dev;
struct iio_chan_spec;
struct iio_trigger;
struct iio_buffer;

struct iio_chan_spec_ext_info {
    const char *name;
    enum iio_shared_by shared;
    ssize_t (*read)(struct iio_dev *, uintptr_t private, struct iio_chan_spec const *, char *buf);
    ssize_t (*write)(struct iio_dev *, uintptr_t private, struct iio_chan_spec const *, const char *buf, size_t len);
    uintptr_t private;
};

struct iio_event_spec {
    enum iio_event_type type;
    enum iio_event_direction dir;
    unsigned long mask_separate;
    unsigned long mask_shared_by_type;
    unsigned long mask_shared_by_dir;
    unsigned long mask_shared_by_all;
};

struct iio_scan_type {
    char sign;
    u8 realbits;
    u8 storagebits;
    u8 shift;
    u8 repeat;
    enum iio_endian endianness;
};

struct iio_chan_spec {
    enum iio_chan_type type;
    int channel;
    int channel2;
    unsigned long address;
    int scan_index;
    struct iio_scan_type scan_type;
    long info_mask_separate;
    long info_mask_separate_available;
    long info_mask_shared_by_type;
    long info_mask_shared_by_type_available;
    long info_mask_shared_by_dir;
    long info_mask_shared_by_dir_available;
    long info_mask_shared_by_all;
    long info_mask_shared_by_all_available;
    const struct iio_event_spec *event_spec;
    unsigned int num_event_specs;
    const struct iio_chan_spec_ext_info *ext_info;
    const char *extend_name;
    const char *datasheet_name;
    unsigned modified:1;
    unsigned indexed:1;
    unsigned output:1;
    unsigned differential:1;
};

#define IIO_CHAN_SOFT_TIMESTAMP(_si) { \
    .type = IIO_TIMESTAMP, .channel = -1, .scan_index = _si, \
    .scan_type = { .sign = 's', .realbits = 64, .storagebits = 64 }, }

struct iio_info {
    const struct attribute_group *event_attrs;
    const struct attribute_group *attrs;
    int (*read_raw)(struct iio_dev *indio_dev, struct iio_chan_spec const *chan, int *val, int *val2, long mask);
    int (*read_raw_multi)(struct iio_dev *indio_dev, struct iio_chan_spec const *chan, int max_len, int *vals, int *val_len, long mask);
    int (*read_avail)(struct iio_dev *indio_dev, struct iio_chan_spec const *chan, const int **vals, int *type, int *length, long mask);
    int (*write_raw)(struct iio_dev *indio_dev, struct iio_chan_spec const *chan, int val, int val2, long mask);
    int (*read_label)(struct iio_dev *indio_dev, struct iio_chan_spec const *chan, char *label);
    int (*write_raw_get_fmt)(struct iio_dev *indio_dev, struct iio_chan_spec const *chan, long mask);
    int (*read_event_config)(struct iio_dev *indio_dev, const struct iio_chan_spec *chan, enum iio_event_type type, enum iio_event_direction dir);
    int (*write_event_config)(struct iio_dev *indio_dev, const struct iio_chan_spec *chan, enum iio_event_type type, enum iio_event_direction dir, int state);
    int (*read_event_value)(struct iio_dev *indio_dev, const struct iio_chan_spec *chan, enum iio_event_type type, enum iio_event_direction dir, enum iio_event_info info, int *val, int *val2);
    int (*write_event_value)(struct iio_dev *indio_dev, const struct iio_chan_spec *chan, enum iio_event_type type, enum iio_event_direction dir, enum iio_event_info info, int val, int val2);
    int (*read_event_label)(struct iio_dev *indio_dev, struct iio_chan_spec const *chan, enum iio_event_type type, enum iio_event_direction dir, char *label);
    int (*validate_trigger)(struct iio_dev *indio_dev, struct iio_trigger *trig);
    int (*update_scan_mode)(struct iio_dev *indio_dev, const unsigned long *scan_mask);
    int (*debugfs_reg_access)(struct iio_dev *indio_dev, unsigned reg, unsigned writeval, unsigned *readval);
    int (*hwfifo_set_watermark)(struct iio_dev *indio_dev, unsigned val);
    int (*hwfifo_flush_to_buffer)(struct iio_dev *indio_dev, unsigned count);
};

#define INDIO_DIRECT_MODE        0x01
#define INDIO_BUFFER_TRIGGERED   0x02
#define INDIO_BUFFER_SOFTWARE    0x04
#define INDIO_BUFFER_HARDWARE    0x08
#define INDIO_EVENT_TRIGGERED    0x10
#define INDIO_HARDWARE_TRIGGERED 0x20
#define INDIO_ALL_BUFFER_MODES (INDIO_BUFFER_TRIGGERED | INDIO_BUFFER_HARDWARE | INDIO_BUFFER_SOFTWARE)
#define INDIO_MAX_RAW_ELEMENTS 4
#define IIO_DMA_MINALIGN ARCH_DMA_MINALIGN
#define __iio_aligned __aligned(IIO_DMA_MINALIGN)

struct iio_dev {
    int modes;
    struct device dev;
    struct iio_trigger *trig;
    const unsigned long *available_scan_masks;
    unsigned masklength;
    const unsigned long *active_scan_mask;
    bool scan_timestamp;
    const struct iio_chan_spec *channels;
    int num_channels;
    const char *name;
    const char *label;
    const struct iio_info *info;
    void *priv;
    int id;                 /* N in iio:deviceN */
};

static inline void *iio_priv(const struct iio_dev *indio_dev) { return indio_dev->priv; }
#define dev_to_iio_dev(d) container_of(d, struct iio_dev, dev)
static inline void iio_device_set_drvdata(struct iio_dev *i, void *data) { dev_set_drvdata(&i->dev, data); }
static inline void *iio_device_get_drvdata(const struct iio_dev *i) { return dev_get_drvdata(&i->dev); }
static inline int iio_device_id(struct iio_dev *i) { return i->id; }
struct iio_dev *iio_device_alloc(struct device *parent, int sizeof_priv);
struct iio_dev *devm_iio_device_alloc(struct device *parent, int sizeof_priv);
static inline void iio_device_free(struct iio_dev *i) { (void)i; }
int iio_device_register(struct iio_dev *indio_dev);
int devm_iio_device_register(struct device *dev, struct iio_dev *indio_dev);
static inline void iio_device_unregister(struct iio_dev *i) { (void)i; }
/* no buffer is ever enabled, so direct mode is always free */
static inline int iio_device_claim_direct_mode(struct iio_dev *i) { (void)i; return 0; }
static inline void iio_device_release_direct_mode(struct iio_dev *i) { (void)i; }
static inline s64 iio_get_time_ns(const struct iio_dev *i) { (void)i; return ktime_get_ns(); }
ssize_t iio_format_value(char *buf, unsigned int type, int size, int *vals);
int iio_str_to_fixpoint(const char *str, int fract_mult, int *integer, int *fract);

/* sysfs.h */
struct iio_dev_attr {
    struct device_attribute dev_attr;
    u64 address;
    struct iio_chan_spec const *c;
    struct iio_buffer *buffer;
};
#define to_iio_dev_attr(_dev_attr) container_of(_dev_attr, struct iio_dev_attr, dev_attr)
ssize_t iio_read_const_attr(struct device *dev, struct device_attribute *attr, char *len);
struct iio_const_attr {
    const char *string;
    struct device_attribute dev_attr;
};
#define to_iio_const_attr(_dev_attr) container_of(_dev_attr, struct iio_const_attr, dev_attr)
#define IIO_ATTR(_name, _mode, _show, _store, _addr) { .dev_attr = __ATTR(_name, _mode, _show, _store), .address = _addr }
#define IIO_ATTR_RO(_name, _addr) { .dev_attr = __ATTR_RO(_name), .address = _addr }
#define IIO_ATTR_WO(_name, _addr) { .dev_attr = __ATTR_WO(_name), .address = _addr }
#define IIO_ATTR_RW(_name, _addr) { .dev_attr = __ATTR_RW(_name), .address = _addr }
#define IIO_DEVICE_ATTR(_name, _mode, _show, _store, _addr) struct iio_dev_attr iio_dev_attr_##_name = IIO_ATTR(_name, _mode, _show, _store, _addr)
#define IIO_DEVICE_ATTR_RO(_name, _addr) struct iio_dev_attr iio_dev_attr_##_name = IIO_ATTR_RO(_name, _addr)
#define IIO_DEVICE_ATTR_WO(_name, _addr) struct iio_dev_attr iio_dev_attr_##_name = IIO_ATTR_WO(_name, _addr)
#define IIO_DEVICE_ATTR_RW(_name, _addr) struct iio_dev_attr iio_dev_attr_##_name = IIO_ATTR_RW(_name, _addr)
#define IIO_DEVICE_ATTR_NAMED(_vname, _name, _mode, _show, _store, _addr) struct iio_dev_attr iio_dev_attr_##_vname = IIO_ATTR(_name, _mode, _show, _store, _addr)
#define IIO_CONST_ATTR(_name, _string) struct iio_const_attr iio_const_attr_##_name = { .string = _string, .dev_attr = __ATTR(_name, S_IRUGO, iio_read_const_attr, NULL) }
#define IIO_CONST_ATTR_NAMED(_vname, _name, _string) struct iio_const_attr iio_const_attr_##_vname = { .string = _string, .dev_attr = __ATTR(_name, S_IRUGO, iio_read_const_attr, NULL) }
#define IIO_STATIC_CONST_DEVICE_ATTR(_name, _string) \
    static ssize_t iio_const_dev_attr_show_##_name(struct device *dev, struct device_attribute *attr, char *buf) \
    { return sysfs_emit(buf, "%s\n", _string); } \
    static IIO_DEVICE_ATTR(_name, 0444, iio_const_dev_attr_show_##_name, NULL, 0)
#define IIO_DEV_ATTR_SAMP_FREQ(_mode, _show, _store) IIO_DEVICE_ATTR(sampling_frequency, _mode, _show, _store, 0)
#define IIO_DEV_ATTR_SAMP_FREQ_AVAIL(_show) IIO_DEVICE_ATTR(sampling_frequency_available, S_IRUGO, _show, NULL, 0)
#define IIO_CONST_ATTR_SAMP_FREQ_AVAIL(_string) IIO_CONST_ATTR(sampling_frequency_available, _string)
#define IIO_DEV_ATTR_INT_TIME_AVAIL(_show) IIO_DEVICE_ATTR(integration_time_available, S_IRUGO, _show, NULL, 0)
#define IIO_CONST_ATTR_INT_TIME_AVAIL(_string) IIO_CONST_ATTR(integration_time_available, _string)
#define IIO_DEV_ATTR_TEMP_RAW(_show) IIO_DEVICE_ATTR(in_temp_raw, S_IRUGO, _show, NULL, 0)
#define IIO_CONST_ATTR_TEMP_OFFSET(_string) IIO_CONST_ATTR(in_temp_offset, _string)
#define IIO_CONST_ATTR_TEMP_SCALE(_string) IIO_CONST_ATTR(in_temp_scale, _string)

/* events.h */
#define IIO_EVENT_CODE(chan_type, diff, modifier, direction, type, chan, chan1, chan2) \
    (((u64)type << 56) | ((u64)diff << 55) | ((u64)direction << 48) | ((u64)modifier << 40) | \
     ((u64)chan_type << 32) | (((u16)chan2) << 16) | ((u16)chan1))
#define IIO_MOD_EVENT_CODE(chan_type, number, modifier, type, direction) \
    IIO_EVENT_CODE(chan_type, 0, modifier, direction, type, number, 0, 0)
#define IIO_UNMOD_EVENT_CODE(chan_type, number, type, direction) \
    IIO_EVENT_CODE(chan_type, 0, 0, direction, type, number, 0, 0)
static inline int iio_push_event(struct iio_dev *i, u64 ev_code, s64 timestamp) { (void)i; (void)ev_code; (void)timestamp; return 0; }

/* buffer.h, trigger*.h: set up, never run */
struct iio_buffer_setup_ops {
    int (*preenable)(struct iio_dev *);
    int (*postenable)(struct iio_dev *);
    int (*predisable)(struct iio_dev *);
    int (*postdisable)(struct iio_dev *);
    bool (*validate_scan_mask)(struct iio_dev *indio_dev, const unsigned long *scan_mask);
};
struct iio_poll_func {
    struct iio_dev *indio_dev;
    irqreturn_t (*h)(int irq, void *p);
    irqreturn_t (*thread)(int irq, void *p);
    int type;
    char *name;
    int id;
    s64 timestamp;
};
/* include/linux/iio/iio.h: an enum channel attribute */
struct iio_enum {
    const char * const *items;
    unsigned int num_items;
    int (*set)(struct iio_dev *, const struct iio_chan_spec *, unsigned int);
    int (*get)(struct iio_dev *, const struct iio_chan_spec *);
};
ssize_t iio_enum_available_read(struct iio_dev *indio_dev, uintptr_t priv, const struct iio_chan_spec *chan, char *buf);
ssize_t iio_enum_read(struct iio_dev *indio_dev, uintptr_t priv, const struct iio_chan_spec *chan, char *buf);
ssize_t iio_enum_write(struct iio_dev *indio_dev, uintptr_t priv, const struct iio_chan_spec *chan, const char *buf, size_t len);
#define IIO_ENUM(_name, _shared, _e) \
{ .name = (_name), .shared = (_shared), .read = iio_enum_read, .write = iio_enum_write, .private = (uintptr_t)(_e), }
#define IIO_ENUM_AVAILABLE(_name, _shared, _e) \
{ .name = (_name "_available"), .shared = _shared, .read = iio_enum_available_read, .private = (uintptr_t)(_e), }

/* Verbatim from Linux v6.8 include/linux/iio/iio.h: the mounting matrix */
/**
 * struct iio_mount_matrix - iio mounting matrix
 * @rotation: 3 dimensional space rotation matrix defining sensor alignment with
 *            main hardware
 */
struct iio_mount_matrix {
	const char *rotation[9];
};

ssize_t iio_show_mount_matrix(struct iio_dev *indio_dev, uintptr_t priv,
			      const struct iio_chan_spec *chan, char *buf);
int iio_read_mount_matrix(struct device *dev, struct iio_mount_matrix *matrix);

typedef const struct iio_mount_matrix *
	(iio_get_mount_matrix_t)(const struct iio_dev *indio_dev,
				 const struct iio_chan_spec *chan);

/**
 * IIO_MOUNT_MATRIX() - Initialize mount matrix extended channel attribute
 * @_shared:	Whether the attribute is shared between all channels
 * @_get:	Pointer to an iio_get_mount_matrix_t accessor
 */
#define IIO_MOUNT_MATRIX(_shared, _get) \
{ \
	.name = "mount_matrix", \
	.shared = (_shared), \
	.read = iio_show_mount_matrix, \
	.private = (uintptr_t)(_get), \
}

struct iio_trigger { const struct iio_trigger_ops *ops; const char *name; void *priv; };
/* a trigger needs an interrupt, which a new_device client never has: allocated, never fired */
static inline struct iio_trigger *devm_iio_trigger_alloc(struct device *parent, const char *fmt, ...)
{ struct iio_trigger *t = devm_kzalloc(parent, sizeof(*t), GFP_KERNEL); (void)fmt; return t; }
static inline void iio_trigger_set_drvdata(struct iio_trigger *t, void *d) { t->priv = d; }
static inline void *iio_trigger_get_drvdata(struct iio_trigger *t) { return t->priv; }
static inline int iio_trigger_register(struct iio_trigger *t) { (void)t; return 0; }
static inline int devm_iio_trigger_register(struct device *d, struct iio_trigger *t) { (void)d; (void)t; return 0; }
static inline void iio_trigger_unregister(struct iio_trigger *t) { (void)t; }
static inline void iio_trigger_poll(struct iio_trigger *t) { (void)t; }
static inline void iio_trigger_poll_nested(struct iio_trigger *t) { (void)t; }
static inline struct iio_trigger *iio_trigger_get(struct iio_trigger *t) { return t; }
static inline irqreturn_t iio_trigger_generic_data_rdy_poll(int irq, void *p) { (void)irq; (void)p; return IRQ_HANDLED; }
struct iio_trigger_ops { int (*set_trigger_state)(struct iio_trigger *trig, bool state); void (*reenable)(struct iio_trigger *trig); int (*validate_device)(struct iio_trigger *trig, struct iio_dev *indio_dev); };
static inline irqreturn_t iio_pollfunc_store_time(int irq, void *p) { (void)irq; (void)p; return IRQ_WAKE_THREAD; }
static inline int iio_triggered_buffer_setup(struct iio_dev *i, irq_handler_t h, irq_handler_t t, const struct iio_buffer_setup_ops *o) { (void)i; (void)h; (void)t; (void)o; return 0; }
static inline int devm_iio_triggered_buffer_setup(struct device *d, struct iio_dev *i, irq_handler_t h, irq_handler_t t, const struct iio_buffer_setup_ops *o) { (void)d; (void)i; (void)h; (void)t; (void)o; return 0; }
static inline void iio_triggered_buffer_cleanup(struct iio_dev *i) { (void)i; }
static inline void iio_trigger_notify_done(struct iio_trigger *t) { (void)t; }
static inline int iio_push_to_buffers_with_timestamp(struct iio_dev *i, void *data, s64 ts) { (void)i; (void)data; (void)ts; return 0; }
static inline int iio_push_to_buffers(struct iio_dev *i, const void *data) { (void)i; (void)data; return 0; }
static inline bool iio_buffer_enabled(struct iio_dev *i) { (void)i; return false; }
#define iio_for_each_active_channel(indio_dev, chan) for ((chan) = 0; (chan) < 0; (chan)++)
#define for_each_set_bit_scan(b, m, n) for ((b) = 0; (b) < 0; (b)++)

#endif
