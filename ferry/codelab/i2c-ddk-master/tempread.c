/*
 * tempread: an application that reads a TMP102-style sensor through any QNX I2C master driver,
 * using only the standard DCMD_I2C_* devctls from <hw/i2c.h>.
 *
 *   tempread [/dev/i2c5]
 *
 * It reads the temperature three times, sets the high limit and reads it back, then talks to
 * an address where nothing answers. Exits 0 when everything behaved as expected.
 */
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <hw/i2c.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define SENSOR 0x48
#define ABSENT 0x49

/* Write the register pointer, repeated start, read two bytes: one devctl, one transfer */
static int read_reg(int fd, unsigned addr, uint8_t reg, uint16_t *val)
{
    struct {
        i2c_sendrecv_t hdr;
        uint8_t data[2];             /* the pointer going out, the register coming back */
    } m = {.hdr = {.slave = {addr, I2C_ADDRFMT_7BIT}, .send_len = 1, .recv_len = 2, .stop = 1},
           .data = {reg}};
    int err = devctl(fd, DCMD_I2C_SENDRECV, &m, sizeof(m), NULL);

    if (err == EOK) {
        *val = (uint16_t)(m.data[0] << 8 | m.data[1]);
    }
    return err;
}

/* Write the pointer and a 16-bit value, most significant byte first */
static int write_reg(int fd, unsigned addr, uint8_t reg, uint16_t val)
{
    struct {
        i2c_send_t hdr;
        uint8_t data[3];
    } m = {.hdr = {.slave = {addr, I2C_ADDRFMT_7BIT}, .len = 3, .stop = 1},
           .data = {reg, val >> 8, val & 0xFF}};

    return devctl(fd, DCMD_I2C_SEND, &m, sizeof(m), NULL);
}

static double celsius(uint16_t raw)
{
    return (int16_t)raw / 16 * 0.0625;   /* 12 bits, left-aligned, 0.0625 C per step */
}

int main(int argc, char *argv[])
{
    const char *path = argc > 1 ? argv[1] : "/dev/i2c5";
    uint16_t v = 0;
    i2c_status_t st = 0;
    int bad = 0, err, fd;

    fd = open(path, O_RDWR);
    if (fd == -1) {
        fprintf(stderr, "tempread: open %s: %s\n", path, strerror(errno));
        return 1;
    }

    for (int i = 0; i < 3; i++) {
        err = read_reg(fd, SENSOR, 0x00, &v);
        printf("temperature  %s  raw 0x%04x  %.2f C\n", strerror(err), v, celsius(v));
        bad |= err != EOK;
    }

    err = write_reg(fd, SENSOR, 0x03, 0x1E00);                /* high limit: 30.00 C */
    bad |= err != EOK || read_reg(fd, SENSOR, 0x03, &v) != EOK || v != 0x1E00;
    printf("high limit   %s  raw 0x%04x  %.2f C\n", strerror(err), v, celsius(v));

    err = read_reg(fd, ABSENT, 0x00, &v);
    if (devctl(fd, DCMD_I2C_STATUS, &st, sizeof(st), NULL) != EOK) {
        st = 0;
    }
    printf("address 0x%02x %s (devctl returned %d), DCMD_I2C_STATUS 0x%x\n",
           ABSENT, strerror(err), err, (unsigned)st);
    bad |= err != EIO;

    close(fd);
    printf("%s\n", bad ? "FAIL" : "PASS");
    return bad;
}
