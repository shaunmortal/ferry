/*
 * i2c-tempsim: an I2C master driver for QNX 8.0, written with the I2C DDK (libi2c-master).
 * Its "controller" is simulated, with one TMP102-style temperature sensor at address 0x48,
 * so it runs on QEMU with no I2C hardware.
 *
 *   i2c-tempsim --u 5 &          -> /dev/i2c5
 *
 * libi2c-master provides main(), the resource manager at /dev/i2c<unit> and the standard
 * DCMD_I2C_* devctls. This file provides only the controller: i2c_master_getfuncs() hands
 * the library a table of functions, and the library calls them for every client request.
 * On a real board, these are the functions that would touch the controller's registers.
 */
#include <errno.h>
#include <hw/i2c.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define SENSOR_ADDR 0x48   /* where the simulated sensor answers */
#define REG_TEMP    0x00   /* temperature, read-only: 12 bits, 0.0625 C per step, left-aligned */
#define REG_CONFIG  0x01
#define REG_TLOW    0x02
#define REG_THIGH   0x03

/* Every call from libi2c-master is logged, so you can see which function serves which devctl */
#define trace(...) fprintf(stderr, "i2c-tempsim: " __VA_ARGS__)

struct tempsim {
    unsigned addr;          /* the address the next transfer goes to (set_slave_addr) */
    unsigned speed;         /* the bus speed a client asked for, in Hz */
    uint8_t pointer;        /* the sensor's register pointer: the first byte of every write */
    uint16_t regs[4];       /* the sensor's registers */
    unsigned reads;         /* temperature reads so far: each warms the sensor by 0.25 C */
};

/* What a controller reports when nobody acknowledges the address */
static const i2c_status_t ADDR_NACK = I2C_STATUS_DONE | I2C_STATUS_NACK | I2C_STATUS_ADDR_NACK;

static void *tempsim_init(int argc, char *argv[])
{
    struct tempsim *d = calloc(1, sizeof *d);

    trace("init(argc %d)", argc);       /* the options libi2c-master did not take */
    for (int i = 0; i < argc; i++) {
        fprintf(stderr, " %s", argv[i]);
    }
    fprintf(stderr, "\n");

    if (d == NULL) {
        return NULL;
    }
    d->speed = 100000;
    d->regs[REG_CONFIG] = 0x60A0;    /* the TMP102's power-on values */
    d->regs[REG_TLOW] = 0x4B00;      /* 75 C */
    d->regs[REG_THIGH] = 0x5000;     /* 80 C */
    trace("simulated controller ready, sensor at 0x%02x\n", SENSOR_ADDR);
    return d;
}

static void tempsim_fini(void *hdl)
{
    trace("fini\n");
    free(hdl);
}

static uint16_t temperature(struct tempsim *d)
{
    unsigned sixteenths = 21 * 16 + 8 + 4 * d->reads++;   /* 21.5 C, then +0.25 C a read */
    return (uint16_t)(sixteenths << 4);
}

/* A write: the first byte sets the pointer; two more bytes write that register */
static i2c_status_t tempsim_send(void *hdl, void *buf, unsigned int len, unsigned int stop)
{
    struct tempsim *d = hdl;
    const uint8_t *b = buf;

    trace("send(%u bytes, stop %u)\n", len, stop);
    if (d->addr != SENSOR_ADDR) {
        return ADDR_NACK;
    }
    if (len >= 1) {
        d->pointer = b[0] & 0x03;
    }
    if (len >= 3 && d->pointer != REG_TEMP) {
        d->regs[d->pointer] = (uint16_t)(b[1] << 8 | b[2]);
    }
    return I2C_STATUS_DONE;
}

/* A read: the register the pointer selects, most significant byte first */
static i2c_status_t tempsim_recv(void *hdl, void *buf, unsigned int len, unsigned int stop)
{
    struct tempsim *d = hdl;
    uint8_t *b = buf;
    uint16_t v;

    trace("recv(%u bytes, stop %u)\n", len, stop);
    if (d->addr != SENSOR_ADDR) {
        return ADDR_NACK;
    }
    v = d->pointer == REG_TEMP ? temperature(d) : d->regs[d->pointer];
    for (unsigned i = 0; i < len; i++) {
        b[i] = i % 2 == 0 ? v >> 8 : v & 0xFF;
    }
    return I2C_STATUS_DONE;
}

/* DCMD_I2C_SENDRECV: a write, a repeated start, then a read, as one transfer */
static i2c_status_t tempsim_xfer(void *const hdl, void *const sbuf, const uint32_t slen,
                                 void *const rbuf, const uint32_t rlen)
{
    i2c_status_t st = I2C_STATUS_DONE;

    trace("xfer(send %u, recv %u)\n", (unsigned)slen, (unsigned)rlen);
    if (slen != 0) {
        st = tempsim_send(hdl, sbuf, slen, rlen == 0);
    }
    if (rlen != 0 && st == I2C_STATUS_DONE) {
        st = tempsim_recv(hdl, rbuf, rlen, 1);
    }
    return st;
}

static int tempsim_abort(void *hdl, int rcvid)
{
    (void)hdl;
    trace("abort(rcvid %d)\n", rcvid);   /* transfers finish at once here: nothing to abort */
    return 0;
}

static int tempsim_set_slave_addr(void *hdl, unsigned int addr, i2c_addrfmt_t fmt)
{
    struct tempsim *d = hdl;

    trace("set_slave_addr(0x%02x)\n", addr);
    if (fmt != I2C_ADDRFMT_7BIT || addr > 0x7F) {
        errno = EINVAL;
        return -1;
    }
    d->addr = addr;
    return 0;
}

static int tempsim_set_bus_speed(void *hdl, unsigned int speed, unsigned int *ospeed)
{
    struct tempsim *d = hdl;

    trace("set_bus_speed(%u)\n", speed);
    if (speed == 0 || speed > 400000) {
        errno = EINVAL;
        return -1;
    }
    d->speed = speed;
    if (ospeed != NULL) {
        *ospeed = speed;
    }
    return 0;
}

static int tempsim_driver_info(void *hdl, i2c_driver_info_t *info)
{
    (void)hdl;
    trace("driver_info\n");
    info->speed_mode = I2C_SPEED_STANDARD | I2C_SPEED_FAST;
    info->addr_mode = I2C_ADDRFMT_7BIT;
    info->verbosity = 0;
    info->caps = 0;
    return 0;
}

static int tempsim_ctl(void *hdl, int cmd, void *msg, int msglen, int *nbytes, int *info)
{
    (void)hdl; (void)msg; (void)msglen; (void)nbytes; (void)info;
    trace("ctl(cmd 0x%x)\n", (unsigned)cmd);
    return ENOTTY;                   /* no driver-specific devctls */
}

static int tempsim_bus_reset(void *hdl)
{
    (void)hdl;
    trace("bus_reset\n");
    return EOK;
}

static int tempsim_version_info(i2c_libversion_t *version)
{
    version->major = I2CLIB_VERSION_MAJOR;
    version->minor = I2CLIB_VERSION_MINOR;
    version->revision = I2CLIB_REVISION;
    return 0;
}

/* The one symbol libi2c-master looks for: the table of this controller's functions */
int i2c_master_getfuncs(i2c_master_funcs_t *funcs, int tabsize)
{
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, init, tempsim_init, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, fini, tempsim_fini, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, send, tempsim_send, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, recv, tempsim_recv, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, xfer, tempsim_xfer, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, abort, tempsim_abort, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, set_slave_addr, tempsim_set_slave_addr, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, set_bus_speed, tempsim_set_bus_speed, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, driver_info, tempsim_driver_info, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, ctl, tempsim_ctl, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, bus_reset, tempsim_bus_reset, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, version_info, tempsim_version_info, tabsize);
    return 0;
}
