/*
 * i2c-sim: an I2C master driver for QNX 8.0 built on the I2C DDK (libi2c-master), for a
 * simulated controller with one pressure sensor (sim280) at address 0x76.
 *
 *   i2c-sim --u 1          -> /dev/i2c1
 *
 * libi2c-master provides main(), the resource manager at /dev/i2c<unit> and the DCMD_I2C_*
 * devctls; this file provides the controller functions through i2c_master_getfuncs().
 * The physical truth comes from sim280_truth(); simctl injects faults through /sim280.
 */
#include "sim280.h"
#include <errno.h>
#include <hw/i2c.h>
#include <stdio.h>
#include <stdlib.h>

struct sim {
    sim280 chip;
    unsigned addr;
    unsigned speed;
    struct sim280_shm *shm;
};

static const i2c_status_t NAK = I2C_STATUS_DONE | I2C_STATUS_NACK | I2C_STATUS_ADDR_NACK;

static void *sim_init(int argc, char *argv[])
{
    (void)argc; (void)argv;   /* --u and the rest belong to libi2c-master */
    struct sim *d = calloc(1, sizeof *d);
    if (d == NULL) {
        return NULL;
    }
    d->shm = sim280_shm_open(1);
    if (d->shm == NULL) {
        perror("i2c-sim: shm_open " SIM280_SHM);
        free(d);
        return NULL;
    }
    sim280_reset(&d->chip);
    d->speed = 100000;
    fprintf(stderr, "i2c-sim: simulated controller up, sim280 at 0x%02x\n", SIM280_ADDR);
    return d;
}

static void sim_fini(void *hdl)
{
    free(hdl);
}

static int present(const struct sim *d)
{
    return d->addr == SIM280_ADDR && !(d->shm->fault & SIM280_FAULT_NAK);
}

static i2c_status_t sim_send(void *hdl, void *buf, unsigned int len, unsigned int stop)
{
    struct sim *d = hdl;
    (void)stop;
    if (!present(d)) {
        return NAK;
    }
    sim280_write(&d->chip, buf, len);
    d->shm->writes++;
    d->shm->resets = d->chip.resets;
    return I2C_STATUS_DONE;
}

static i2c_status_t sim_recv(void *hdl, void *buf, unsigned int len, unsigned int stop)
{
    struct sim *d = hdl;
    int32_t t;
    uint32_t p;
    (void)stop;
    if (!present(d)) {
        return NAK;
    }
    sim280_now_truth(d->shm, &t, &p);
    sim280_read(&d->chip, buf, len, t, p);
    d->shm->reads++;
    return I2C_STATUS_DONE;
}

static i2c_status_t sim_xfer(void *const hdl, void *const sbuf, const uint32_t slen,
                             void *const rbuf, const uint32_t rlen)
{
    i2c_status_t st = I2C_STATUS_DONE;
    if (slen != 0) {
        st = sim_send(hdl, sbuf, slen, rlen == 0);
    }
    if (rlen != 0 && st == I2C_STATUS_DONE) {
        st = sim_recv(hdl, rbuf, rlen, 1);
    }
    return st;
}

static int sim_abort(void *hdl, int rcvid)
{
    (void)hdl; (void)rcvid;
    return 0;
}

static int sim_set_slave_addr(void *hdl, unsigned int addr, i2c_addrfmt_t fmt)
{
    struct sim *d = hdl;
    if (fmt != I2C_ADDRFMT_7BIT || addr > 0x7F) {
        errno = EINVAL;
        return -1;
    }
    d->addr = addr;
    return 0;
}

static int sim_set_bus_speed(void *hdl, unsigned int speed, unsigned int *ospeed)
{
    struct sim *d = hdl;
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

static int sim_driver_info(void *hdl, i2c_driver_info_t *info)
{
    (void)hdl;
    info->speed_mode = I2C_SPEED_STANDARD | I2C_SPEED_FAST;
    info->addr_mode = I2C_ADDRFMT_7BIT;
    info->verbosity = 0;
    info->caps = 0;
    return 0;
}

static int sim_ctl(void *hdl, int cmd, void *msg, int msglen, int *nbytes, int *info)
{
    (void)hdl; (void)cmd; (void)msg; (void)msglen; (void)nbytes; (void)info;
    return ENOTTY;
}

static int sim_bus_reset(void *hdl)
{
    (void)hdl;
    return EOK;
}

static int sim_version_info(i2c_libversion_t *version)
{
    version->major = I2CLIB_VERSION_MAJOR;
    version->minor = I2CLIB_VERSION_MINOR;
    version->revision = I2CLIB_REVISION;
    return 0;
}

int i2c_master_getfuncs(i2c_master_funcs_t *funcs, int tabsize)
{
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, init, sim_init, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, fini, sim_fini, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, send, sim_send, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, recv, sim_recv, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, abort, sim_abort, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, set_slave_addr, sim_set_slave_addr, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, set_bus_speed, sim_set_bus_speed, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, driver_info, sim_driver_info, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, ctl, sim_ctl, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, bus_reset, sim_bus_reset, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, version_info, sim_version_info, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, xfer, sim_xfer, tabsize);
    return 0;
}
