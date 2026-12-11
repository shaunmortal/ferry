/*
 * i2c-ferry: the QNX side of Ferry's simulated I2C bus. An I2C master driver on the QNX 8.0
 * DDK (libi2c-master) whose chips are served by the shared fchip model (../chip/fchip.c), the
 * same code as the Linux adapter (../linux/ferry_i2c.c): a driver sees the same chips and puts
 * the same bytes on the bus on both systems.
 *
 *   i2c-ferry -c 0x40:byte,0x48:word [--u N]      bus at /dev/i2cN, default /dev/i2c9
 *
 * libi2c-master provides main(), /dev/i2cN and the DCMD_I2C_* devctls; this file provides the
 * controller functions. A second thread serves control files with the Linux debugfs semantics:
 *   /dev/ferry/bus        the bus device path, as text
 *   /dev/ferry/chip-0xNN  the chip's state image (binary; one write at offset 0 sets it, or a
 *                         prefix of it, and resets the pointer; longer than the image: EINVAL)
 *   /dev/ferry/log        one line per message: "w 40 e3", "r 40 66 34", "n 50" (NAK);
 *                         writing anything clears it
 */
#include "fchip.h"
#include <errno.h>
#include <hw/i2c.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/neutrino.h>
#include <unistd.h>

#define MAX_CHIPS 8
#define LOG_SIZE (256 * 1024)
#define OVERFLOW_LINE "overflow\n"
#define DEFAULT_UNIT 9
#define DEFAULT_SPEED 100000
#define MAX_SPEED 400000

/* An address NAK, as a real controller reports it; libi2c-master turns it into EIO. */
static const i2c_status_t NAK = I2C_STATUS_DONE | I2C_STATUS_NACK | I2C_STATUS_ADDR_NACK;

static pthread_mutex_t ferry_lock = PTHREAD_MUTEX_INITIALIZER; /* guards fchips[], the log */
static struct fchip fchips[MAX_CHIPS];
static unsigned nfchips;
static char log_buf[LOG_SIZE];
static size_t log_len;
static bool log_full;
static int bus_unit;
static char bus_text[32];

struct bus {                    /* the driver handle; used only by the DDK's thread */
    unsigned addr;
    unsigned speed;
};

enum ctl_kind { CTL_BUS, CTL_LOG, CTL_CHIP };
struct ctl_file {
    iofunc_attr_t attr;         /* first, so ocb->attr points at the ctl_file */
    enum ctl_kind kind;
    struct fchip *chip;
};
static struct ctl_file ctl_files[2 + MAX_CHIPS];
static resmgr_connect_funcs_t ctl_connect;
static resmgr_io_funcs_t ctl_io;

/*
 * libi2c-master takes the bus path only as "--u N" (/dev/i2cN, default unit 0). Wrapped with
 * -Wl,--wrap=_i2c_options to make the default unit 9 and learn the unit for /dev/ferry/bus.
 * ponytail: relies on the lib's private {int unit; unsigned speed} options struct, checked
 * against the SDP 8.0 libi2c-master disassembly; recheck if the DDK is updated.
 */
struct i2c_lib_opts {
    int unit;
    unsigned speed;
};
int __real__i2c_options(struct i2c_lib_opts *o, int argc, char *argv[]);
int __wrap__i2c_options(struct i2c_lib_opts *o, int argc, char *argv[]);

int __wrap__i2c_options(struct i2c_lib_opts *o, int argc, char *argv[])
{
    bool unit_given = false;
    int i, n;

    for (i = 1; i < argc; i++) {
        unit_given |= strncmp(argv[i], "--u", 3) == 0;
    }
    n = __real__i2c_options(o, argc, argv);
    if (n >= 0 && !unit_given) {
        o->unit = DEFAULT_UNIT;
    }
    bus_unit = o->unit;
    return n;
}

static struct fchip *find_chip(unsigned addr)
{
    unsigned i;

    for (i = 0; i < nfchips; i++) {
        if (fchips[i].addr == addr) {
            return &fchips[i];
        }
    }
    return NULL;
}

/* Same format and cap as the Linux log_msg(). Caller holds ferry_lock. */
static void log_msg(char dir, unsigned addr, const uint8_t *buf, unsigned len)
{
    size_t need = 8 + 3 * (size_t)len;   /* "w 40" + " xx" per byte + "\n" + NUL, with slack */
    char *p = log_buf + log_len;
    unsigned i;

    if (log_full) {
        return;
    }
    if (log_len + need > LOG_SIZE - sizeof(OVERFLOW_LINE)) {
        memcpy(p, OVERFLOW_LINE, strlen(OVERFLOW_LINE));
        log_len += strlen(OVERFLOW_LINE);
        log_full = true;
        return;
    }
    p += sprintf(p, "%c %02x", dir, addr);
    for (i = 0; i < len; i++) {
        p += sprintf(p, " %02x", buf[i]);
    }
    *p++ = '\n';
    log_len = (size_t)(p - log_buf);
}

/* One message ('w' or 'r') to the chip at the current slave address. */
static i2c_status_t transfer(const struct bus *b, uint8_t *buf, unsigned len, char dir)
{
    i2c_status_t st = I2C_STATUS_DONE;
    struct fchip *c;

    pthread_mutex_lock(&ferry_lock);
    c = find_chip(b->addr);
    if (c == NULL) {
        log_msg('n', b->addr, NULL, 0);
        st = NAK;
    } else if (dir == 'r') {
        fchip_read(c, buf, len);
        log_msg('r', b->addr, buf, len);
    } else {
        fchip_write(c, buf, len);
        log_msg('w', b->addr, buf, len);
    }
    pthread_mutex_unlock(&ferry_lock);
    return st;
}

static i2c_status_t ferry_send(void *hdl, void *buf, unsigned int len, unsigned int stop)
{
    (void)stop;     /* no bus to hold: a repeated start and a stop look the same to fchip */
    return transfer(hdl, buf, len, 'w');
}

static i2c_status_t ferry_recv(void *hdl, void *buf, unsigned int len, unsigned int stop)
{
    (void)stop;
    return transfer(hdl, buf, len, 'r');
}

/* ---- control files ---- */

static int ctl_read(resmgr_context_t *ctp, io_read_t *msg, void *vocb)
{
    iofunc_ocb_t *ocb = vocb;
    const struct ctl_file *f = (const struct ctl_file *)ocb->attr;
    uint8_t img[FCHIP_STATE_MAX];
    const char *data;
    size_t len, off, n;
    int st = iofunc_read_verify(ctp, msg, ocb, NULL);

    if (st != EOK) {
        return st;
    }
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) {
        return ENOSYS;
    }
    pthread_mutex_lock(&ferry_lock);
    if (f->kind == CTL_BUS) {
        data = bus_text;
        len = strlen(bus_text);
    } else if (f->kind == CTL_LOG) {
        data = log_buf;
        len = log_len;
    } else {
        len = fchip_state_size(f->chip);
        fchip_get_state(f->chip, img, len);
        data = (const char *)img;
    }
    off = ocb->offset < (off_t)len ? (size_t)ocb->offset : len;
    n = len - off < msg->i.nbytes ? len - off : msg->i.nbytes;
    MsgReply(ctp->rcvid, (long)n, data + off, n);   /* under the lock: the log may move on */
    pthread_mutex_unlock(&ferry_lock);
    ocb->offset += (off_t)n;
    return _RESMGR_NOREPLY;
}

static int ctl_write(resmgr_context_t *ctp, io_write_t *msg, void *vocb)
{
    iofunc_ocb_t *ocb = vocb;
    const struct ctl_file *f = (const struct ctl_file *)ocb->attr;
    size_t n = _IO_WRITE_GET_NBYTES(msg);
    uint8_t img[FCHIP_STATE_MAX];
    int st = iofunc_write_verify(ctp, msg, ocb, NULL);

    if (st != EOK) {
        return st;
    }
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) {
        return ENOSYS;
    }
    if (f->kind == CTL_BUS) {
        return EINVAL;
    }
    if (f->kind == CTL_LOG) {
        pthread_mutex_lock(&ferry_lock);
        log_len = 0;
        log_full = false;
        pthread_mutex_unlock(&ferry_lock);
    } else {
        if (ocb->offset != 0 || n > fchip_state_size(f->chip)) {
            return EINVAL;
        }
        if (resmgr_msgget(ctp, img, n, sizeof(msg->i)) != (ssize_t)n) {
            return EFAULT;
        }
        pthread_mutex_lock(&ferry_lock);
        fchip_set_state(f->chip, img, (unsigned)n);
        pthread_mutex_unlock(&ferry_lock);
        ocb->offset += (off_t)n;
    }
    _IO_SET_WRITE_NBYTES(ctp, n);
    return _RESMGR_NPARTS(0);
}

static int ctl_attach(dispatch_t *dpp, struct ctl_file *f, const char *name, mode_t mode)
{
    char path[32];

    snprintf(path, sizeof(path), "/dev/ferry/%s", name);
    iofunc_attr_init(&f->attr, S_IFREG | mode, NULL, NULL);
    f->attr.nbytes = f->kind == CTL_CHIP ? fchip_state_size(f->chip) : 0;
    if (resmgr_attach(dpp, NULL, path, _FTYPE_ANY, 0, &ctl_connect, &ctl_io, &f->attr) == -1) {
        fprintf(stderr, "i2c-ferry: resmgr_attach %s: %s\n", path, strerror(errno));
        return -1;
    }
    return 0;
}

static void *ctl_loop(void *arg)
{
    dispatch_context_t *ctp = arg;

    for (;;) {
        ctp = dispatch_block(ctp);
        if (ctp == NULL) {
            perror("i2c-ferry: dispatch_block");
            return NULL;
        }
        dispatch_handler(ctp);
    }
}

/* Attach the /dev/ferry files here, before the DDK drops privileges; serve them from a new thread. */
static int start_ctl(void)
{
    dispatch_t *dpp = dispatch_create();
    dispatch_context_t *ctp;
    sigset_t all, old;
    pthread_t tid;
    char name[16];
    unsigned i;
    int err;

    if (dpp == NULL) {
        perror("i2c-ferry: dispatch_create");
        return -1;
    }
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &ctl_connect, _RESMGR_IO_NFUNCS, &ctl_io);
    ctl_io.read = ctl_read;
    ctl_io.write = ctl_write;
    ctl_files[0].kind = CTL_BUS;
    ctl_files[1].kind = CTL_LOG;
    if (ctl_attach(dpp, &ctl_files[0], "bus", 0444) || ctl_attach(dpp, &ctl_files[1], "log", 0600)) {
        return -1;
    }
    for (i = 0; i < nfchips; i++) {
        struct ctl_file *f = &ctl_files[2 + i];
        f->kind = CTL_CHIP;
        f->chip = &fchips[i];
        snprintf(name, sizeof(name), "chip-0x%02x", fchips[i].addr);
        if (ctl_attach(dpp, f, name, 0600)) {
            return -1;
        }
    }
    ctp = dispatch_context_alloc(dpp);
    if (ctp == NULL) {
        perror("i2c-ferry: dispatch_context_alloc");
        return -1;
    }
    /* Keep signals off this thread: the DDK's main thread must get SIGTERM to stop. */
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &old);
    err = pthread_create(&tid, NULL, ctl_loop, ctp);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    if (err != EOK) {
        fprintf(stderr, "i2c-ferry: pthread_create: %s\n", strerror(err));
        return -1;
    }
    return 0;
}

/* ---- options ---- */

/* One "0xNN:byte" or "0xNN:word" item; item is modified. */
static int add_chip(char *item)
{
    char *mode = strchr(item, ':');
    char *end;
    unsigned long addr;
    uint8_t m;

    if (mode == NULL) {
        goto bad;
    }
    *mode++ = '\0';
    addr = strtoul(item, &end, 0);
    if (end == item || *end != '\0' || addr > 0x7f) {
        goto bad;
    }
    if (strcmp(mode, "byte") == 0) {
        m = FCHIP_BYTE;
    } else if (strcmp(mode, "word") == 0) {
        m = FCHIP_WORD;
    } else if (strcmp(mode, "stub") == 0) {
        m = FCHIP_STUB;
    } else {
        goto bad;
    }
    if (nfchips == MAX_CHIPS) {
        fprintf(stderr, "i2c-ferry: more than %d chips\n", MAX_CHIPS);
        return -1;
    }
    if (find_chip(addr) != NULL) {
        fprintf(stderr, "i2c-ferry: chip 0x%02lx given twice\n", addr);
        return -1;
    }
    fchip_init(&fchips[nfchips++], (uint8_t)addr, m);
    return 0;
bad:
    fprintf(stderr, "i2c-ferry: bad chip '%s:%s', want 0xNN:byte, 0xNN:word or 0xNN:stub\n",
            item, mode != NULL ? mode : "");
    return -1;
}

static int parse_chips(char *list)
{
    char *save = NULL;
    char *item;

    for (item = strtok_r(list, ",", &save); item != NULL; item = strtok_r(NULL, ",", &save)) {
        if (add_chip(item) != 0) {
            return -1;
        }
    }
    return 0;
}

/* ---- DDK entry points ---- */

static void *ferry_init(int argc, char *argv[])
{
    struct bus *b;
    int opt;

    while ((opt = getopt(argc, argv, "c:")) != -1) {
        if (opt != 'c' || parse_chips(optarg) != 0) {
            fprintf(stderr, "usage: i2c-ferry [-c 0xNN:byte|word|stub,...] [--u unit]\n");
            return NULL;
        }
    }
    snprintf(bus_text, sizeof(bus_text), "/dev/i2c%d\n", bus_unit);
    if (start_ctl() != 0) {
        return NULL;
    }
    b = calloc(1, sizeof(*b));
    if (b == NULL) {
        perror("i2c-ferry: calloc");
        return NULL;
    }
    b->speed = DEFAULT_SPEED;
    fprintf(stderr, "i2c-ferry: /dev/i2c%d with %u chips\n", bus_unit, nfchips);
    return b;
}

static void ferry_fini(void *hdl)
{
    free(hdl);
}

static int ferry_abort(void *hdl, int rcvid)
{
    (void)hdl;
    (void)rcvid;
    return 0;
}

static int ferry_set_slave_addr(void *hdl, unsigned int addr, i2c_addrfmt_t fmt)
{
    struct bus *b = hdl;

    if (fmt != I2C_ADDRFMT_7BIT || addr > 0x7F) {
        errno = EINVAL;
        return -1;
    }
    b->addr = addr;
    return 0;
}

static int ferry_set_bus_speed(void *hdl, unsigned int speed, unsigned int *ospeed)
{
    struct bus *b = hdl;

    if (speed == 0 || speed > MAX_SPEED) {
        errno = EINVAL;
        return -1;
    }
    b->speed = speed;
    if (ospeed != NULL) {
        *ospeed = speed;
    }
    return 0;
}

static int ferry_driver_info(void *hdl, i2c_driver_info_t *info)
{
    (void)hdl;
    info->speed_mode = I2C_SPEED_STANDARD | I2C_SPEED_FAST;
    info->addr_mode = I2C_ADDRFMT_7BIT;
    info->verbosity = 0;
    info->caps = 0;     /* no FORCE_STOP: the lib calls send/recv per message, never xfer */
    return 0;
}

static int ferry_ctl(void *hdl, int cmd, void *msg, int msglen, int *nbytes, int *info)
{
    (void)hdl; (void)cmd; (void)msg; (void)msglen; (void)nbytes; (void)info;
    return ENOTTY;
}

static int ferry_bus_reset(void *hdl)
{
    (void)hdl;
    return EOK;
}

static int ferry_version_info(i2c_libversion_t *version)
{
    version->major = I2CLIB_VERSION_MAJOR;
    version->minor = I2CLIB_VERSION_MINOR;
    version->revision = I2CLIB_REVISION;
    return 0;
}

int i2c_master_getfuncs(i2c_master_funcs_t *funcs, int tabsize)
{
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, init, ferry_init, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, fini, ferry_fini, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, send, ferry_send, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, recv, ferry_recv, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, abort, ferry_abort, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, set_slave_addr, ferry_set_slave_addr, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, set_bus_speed, ferry_set_bus_speed, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, driver_info, ferry_driver_info, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, ctl, ferry_ctl, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, bus_reset, ferry_bus_reset, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, version_info, ferry_version_info, tabsize);
    return 0;
}
