/*
 * i2c-bsc: an I2C master driver for QNX 8.0 on the Raspberry Pi 4's I2C controller, the BSC,
 * written with the I2C DDK (libi2c-master). It is i2c-tempsim with the simulated sensor taken
 * out: send() and recv() program the controller's registers and wait for its interrupt.
 *
 *   i2c-bsc --u 1 &          -> /dev/i2c1, served by BSC1
 *
 * Registers and bits: "BCM2711 ARM Peripherals", chapter 3 (BSC). Run here on QEMU's model of
 * the Raspberry Pi 4 (-M raspi4b), not on a board.
 */
#include <errno.h>
#include <hw/i2c.h>
#include <hw/inout.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <time.h>

#define BSC1_BASE   0xfe804000u     /* BSC1's registers, as the BCM2711 maps them for the CPU */
#define BSC1_IRQ    149             /* its interrupt: 96 + 53, as the BSP's bcm2711.h numbers it */
#define REGS_LEN    0x20
#define CORE_CLOCK  500000000u      /* the clock the BSC divides to make SCL */
#define TIMEOUT_NS  100000000ull    /* give up on a transfer after 100 ms */

#define C     0x00     /* control */
#define S     0x04     /* status */
#define DLEN  0x08     /* how many bytes to transfer */
#define A     0x0c     /* the slave address */
#define FIFO  0x10     /* data in and out, one byte per access */
#define DIV   0x14     /* clock divider */

#define C_I2CEN  0x8000     /* controller enabled */
#define C_INTR   0x0400     /* interrupt while the receive FIFO needs reading */
#define C_INTT   0x0200     /* interrupt while the transmit FIFO needs writing */
#define C_INTD   0x0100     /* interrupt when the transfer is done */
#define C_ST     0x0080     /* start a transfer */
#define C_CLEAR  0x0030     /* empty the FIFO */
#define C_READ   0x0001     /* the transfer is a read */
#define S_CLKT   0x0200     /* the slave stretched the clock too long */
#define S_ERR    0x0100     /* the slave did not acknowledge its address */
#define S_RXD    0x0020     /* the FIFO holds received data */
#define S_TXD    0x0010     /* the FIFO can take data to send */
#define S_DONE   0x0002     /* the transfer is over */

#define trace(...) fprintf(stderr, "i2c-bsc: " __VA_ARGS__)

struct bsc {
    uintptr_t regs;         /* the controller's registers, mapped into this process */
    int iid;                /* this thread's attachment to the controller's interrupt */
    unsigned addr;          /* the address the next transfer goes to (set_slave_addr) */
};

static const i2c_status_t ADDR_NACK = I2C_STATUS_DONE | I2C_STATUS_NACK | I2C_STATUS_ADDR_NACK;

static uint32_t rd(struct bsc *d, unsigned reg)
{
    return in32(d->regs + reg);
}

static void wr(struct bsc *d, unsigned reg, uint32_t val)
{
    out32(d->regs + reg, val);
}

static void *bsc_init(int argc, char *argv[])
{
    struct bsc *d = calloc(1, sizeof *d);

    (void)argc; (void)argv;
    if (d == NULL) {
        return NULL;
    }
    d->regs = mmap_device_io(REGS_LEN, BSC1_BASE);
    if (d->regs == (uintptr_t)MAP_FAILED) {
        perror("i2c-bsc: mmap_device_io");
        free(d);
        return NULL;
    }
    wr(d, C, C_CLEAR);                       /* disabled, interrupts off, FIFO empty */
    wr(d, S, S_CLKT | S_ERR | S_DONE);       /* these three clear when you write 1 */

    /* The library serves every request from this thread, so this thread waits for the interrupt */
    d->iid = InterruptAttachThread(BSC1_IRQ, _NTO_INTR_FLAGS_NO_UNMASK);
    if (d->iid == -1) {
        perror("i2c-bsc: InterruptAttachThread");
        munmap_device_io(d->regs, REGS_LEN);
        free(d);
        return NULL;
    }
    trace("init: BSC1 registers at 0x%x, interrupt %d\n", BSC1_BASE, BSC1_IRQ);
    return d;
}

static void bsc_fini(void *hdl)
{
    struct bsc *d = hdl;

    wr(d, C, C_CLEAR);
    InterruptDetach(d->iid);
    munmap_device_io(d->regs, REGS_LEN);
    free(d);
}

/* Move what the FIFO can move now. Returns the bytes done so far. */
static unsigned move_data(struct bsc *d, uint8_t *buf, unsigned len, unsigned done, int read)
{
    while (done < len && (rd(d, S) & (read ? S_RXD : S_TXD))) {
        if (read) {
            buf[done++] = (uint8_t)rd(d, FIFO);
        } else {
            wr(d, FIFO, buf[done++]);
        }
    }
    return done;
}

/* One transfer: start it, then do what the status register asks at each interrupt */
static i2c_status_t transfer(struct bsc *d, uint8_t *buf, unsigned len, int read)
{
    uint64_t timeout;
    unsigned done = 0, irqs = 0;
    uint32_t s;
    i2c_status_t st;

    wr(d, S, S_CLKT | S_ERR | S_DONE);
    wr(d, A, d->addr);
    wr(d, DLEN, len);
    wr(d, C, C_I2CEN | C_ST | C_CLEAR | C_INTD | (read ? C_READ | C_INTR : C_INTT));
    for (;;) {
        timeout = TIMEOUT_NS;
        TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_INTR, NULL, &timeout, NULL);
        if (InterruptWait(_NTO_INTR_WAIT_FLAGS_UNMASK, NULL) == -1) {
            break;                           /* ETIMEDOUT: no interrupt in 100 ms */
        }
        irqs++;
        if (rd(d, S) & (S_ERR | S_CLKT)) {
            break;
        }
        done = move_data(d, buf, len, done, read);
        if (rd(d, S) & S_DONE) {
            done = move_data(d, buf, len, done, read);   /* a read may leave bytes in the FIFO */
            break;
        }
    }
    s = rd(d, S);
    wr(d, C, C_CLEAR);                       /* interrupts off, controller off until the next one */
    wr(d, S, S_CLKT | S_ERR | S_DONE);

    if (s & S_ERR) {
        st = ADDR_NACK;
    } else if ((s & S_DONE) && done == len) {
        st = I2C_STATUS_DONE;
    } else {
        st = I2C_STATUS_DONE | I2C_STATUS_ERROR;
    }
    trace("%s %u bytes at 0x%02x: %u interrupt(s), S 0x%03x, %u bytes moved, status 0x%x\n",
          read ? "read" : "write", len, d->addr, irqs, (unsigned)s, done, (unsigned)st);
    return st;
}

static i2c_status_t bsc_send(void *hdl, void *buf, unsigned int len, unsigned int stop)
{
    (void)stop;                              /* the BSC ends every transfer with a STOP */
    return transfer(hdl, buf, len, 0);
}

static i2c_status_t bsc_recv(void *hdl, void *buf, unsigned int len, unsigned int stop)
{
    (void)stop;
    return transfer(hdl, buf, len, 1);
}

static int bsc_set_slave_addr(void *hdl, unsigned int addr, i2c_addrfmt_t fmt)
{
    struct bsc *d = hdl;

    if (fmt != I2C_ADDRFMT_7BIT || addr > 0x7F) {
        errno = EINVAL;
        return -1;
    }
    d->addr = addr;
    return 0;
}

static int bsc_set_bus_speed(void *hdl, unsigned int speed, unsigned int *ospeed)
{
    struct bsc *d = hdl;
    unsigned div;

    if (speed == 0 || speed > 400000) {
        errno = EINVAL;
        return -1;
    }
    div = (CORE_CLOCK + speed - 1) / speed;  /* round up: never faster than asked */
    div += div & 1;                          /* the BSC uses an even divider */
    wr(d, DIV, div);
    trace("set_bus_speed(%u): DIV %u, SCL %u Hz\n", speed, div, CORE_CLOCK / div);
    if (ospeed != NULL) {
        *ospeed = CORE_CLOCK / div;
    }
    return 0;
}

static int bsc_driver_info(void *hdl, i2c_driver_info_t *info)
{
    (void)hdl;
    info->speed_mode = I2C_SPEED_STANDARD | I2C_SPEED_FAST;
    info->addr_mode = I2C_ADDRFMT_7BIT;
    info->verbosity = 0;
    info->caps = 0;
    return 0;
}

static int bsc_version_info(i2c_libversion_t *version)
{
    version->major = I2CLIB_VERSION_MAJOR;
    version->minor = I2CLIB_VERSION_MINOR;
    version->revision = I2CLIB_REVISION;
    return 0;
}

/* Eight entries, as in QNX's own i2c-bcm2711: the library's defaults serve the rest */
int i2c_master_getfuncs(i2c_master_funcs_t *funcs, int tabsize)
{
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, init, bsc_init, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, fini, bsc_fini, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, send, bsc_send, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, recv, bsc_recv, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, set_slave_addr, bsc_set_slave_addr, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, set_bus_speed, bsc_set_bus_speed, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, driver_info, bsc_driver_info, tabsize);
    I2C_ADD_FUNC(i2c_master_funcs_t, funcs, version_info, bsc_version_info, tabsize);
    return 0;
}
