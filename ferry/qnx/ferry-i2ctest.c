/*
 * ferry-i2ctest: smoke test of i2c-ferry through the standard QNX I2C devctls.
 *   ferry-i2ctest [/dev/i2c9]       (bus started with -c 0x40:byte,0x48:word)
 * Exits 0 and prints PASS when every step behaves as expected.
 */
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <hw/i2c.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define MAX_DATA 16

static int i2c_send(int fd, unsigned addr, const uint8_t *tx, unsigned len)
{
    struct {
        i2c_send_t hdr;
        uint8_t data[MAX_DATA];
    } m = {.hdr = {.slave = {addr, I2C_ADDRFMT_7BIT}, .len = len, .stop = 1}};

    memcpy(m.data, tx, len);
    return devctl(fd, DCMD_I2C_SEND, &m, sizeof(m.hdr) + len, NULL);
}

/* Write tx, repeated start, read rxlen bytes: one devctl, two messages on the bus. */
static int i2c_sendrecv(int fd, unsigned addr, const uint8_t *tx, unsigned txlen,
                        uint8_t *rx, unsigned rxlen)
{
    struct {
        i2c_sendrecv_t hdr;
        uint8_t data[MAX_DATA];  /* tx going in, rx coming back */
    } m = {.hdr = {.slave = {addr, I2C_ADDRFMT_7BIT}, .send_len = txlen, .recv_len = rxlen, .stop = 1}};
    int err;

    memcpy(m.data, tx, txlen);
    err = devctl(fd, DCMD_I2C_SENDRECV, &m, sizeof(m), NULL);
    if (err == EOK) {
        memcpy(rx, m.data, rxlen);
    }
    return err;
}

int main(int argc, char *argv[])
{
    const char *path = argc > 1 ? argv[1] : "/dev/i2c9";
    static const uint8_t cmd40[] = {0xe3};
    static const uint8_t word48[] = {0x01, 0x60, 0xa0};    /* pointer 0x01, word 0x60a0 */
    static const uint8_t byte50[] = {0x00};
    i2c_status_t st = 0;
    uint8_t rx[2] = {0};
    int bad = 0;
    int fd, err;

    fd = open(path, O_RDWR);
    if (fd == -1) {
        fprintf(stderr, "ferry-i2ctest: open %s: %s\n", path, strerror(errno));
        return 1;
    }

    err = i2c_sendrecv(fd, 0x40, cmd40, sizeof(cmd40), rx, sizeof(rx));
    printf("SENDRECV 0x40 w e3, r 2: %s -> %02x %02x\n", strerror(err), rx[0], rx[1]);
    bad |= err != EOK;

    err = i2c_send(fd, 0x48, word48, sizeof(word48));
    printf("SEND     0x48 01 60 a0:  %s\n", strerror(err));
    bad |= err != EOK;

    err = i2c_send(fd, 0x50, byte50, sizeof(byte50));
    if (devctl(fd, DCMD_I2C_STATUS, &st, sizeof(st), NULL) != EOK) {
        st = 0;
    }
    printf("SEND     0x50 00:        %s (devctl returned %d), DCMD_I2C_STATUS 0x%x\n",
           strerror(err), err, (unsigned)st);
    bad |= err != EIO;

    err = i2c_send(fd, 0x50, byte50, 0);
    printf("SEND     0x50, 0 bytes:  %s (never reaches the driver)\n", strerror(err));
    bad |= err != EOK;

    close(fd);
    printf("%s\n", bad ? "FAIL" : "PASS");
    return bad;
}
