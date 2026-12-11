/*
 * sim280: a model of a common barometric pressure/temperature sensor, register-compatible
 * with the public datasheet of a widely used part (I2C address 0x76, chip id 0x58).
 *
 * Used by i2c-sim (the chip on the simulated bus), the judge in gauge, and simctl.
 * Plain C: the same file builds on the host for tests.
 */
#ifndef SIM280_H
#define SIM280_H
#include <stdint.h>

#define SIM280_ADDR      0x76
#define SIM280_CHIP_ID   0x58
#define SIM280_REG_CALIB 0x88   /* 24 bytes: T1..T3, P1..P9, little endian */
#define SIM280_REG_ID    0xD0
#define SIM280_REG_RESET 0xE0   /* write 0xB6 to reset */
#define SIM280_RESET_KEY 0xB6
#define SIM280_REG_CTRL  0xF4   /* osrs_t[7:5] osrs_p[4:2] mode[1:0] */
#define SIM280_REG_CONF  0xF5
#define SIM280_REG_DATA  0xF7   /* press msb,lsb,xlsb then temp msb,lsb,xlsb */

typedef struct {
    uint16_t T1; int16_t T2, T3;
    uint16_t P1; int16_t P2, P3, P4, P5, P6, P7, P8, P9;
} sim280_calib;

extern const sim280_calib SIM280_CALIB;   /* the datasheet's worked-example values */

/* Reference compensation (datasheet integer formulas). */
int32_t  sim280_comp_T(const sim280_calib *c, int32_t adc_T, int32_t *t_fine); /* 0.01 degC */
uint32_t sim280_comp_P(const sim280_calib *c, int32_t adc_P, int32_t t_fine);  /* Pa * 256 */

/* Inverse: the raw 20-bit ADC value that reads back as the given truth. */
int32_t sim280_raw_T(const sim280_calib *c, int32_t t_centi);
int32_t sim280_raw_P(const sim280_calib *c, uint32_t p_pa, int32_t t_fine);

/* The chip: 256 registers and a register pointer. */
typedef struct {
    uint8_t reg[256];
    uint8_t ptr;
    uint32_t resets;   /* soft resets seen, for evidence */
} sim280;

void sim280_reset(sim280 *s);
/* An I2C write: [reg] sets the pointer; [reg, val, reg, val...] writes registers. */
void sim280_write(sim280 *s, const uint8_t *buf, unsigned len);
/* An I2C read from the pointer (auto-increment); a measuring chip latches the truth first. */
void sim280_read(sim280 *s, uint8_t *buf, unsigned len, int32_t t_centi, uint32_t p_pa);

/* The physical truth: slow weather plus offsets injected by simctl. */
void sim280_truth(double secs, int32_t t_off, int32_t p_off, int32_t *t_centi, uint32_t *p_pa);

/* Shared memory between i2c-sim (owner), simctl (faults) and gauge (judge). */
#define SIM280_SHM       "/sim280"
#define SIM280_SHM_MAGIC 0x53323830u
#define SIM280_FAULT_NAK 0x1u    /* the chip stops acknowledging */

struct sim280_shm {
    uint32_t magic;
    volatile uint32_t fault;
    volatile int32_t t_offset, p_offset;
    volatile uint64_t reads, writes, resets;
};

struct sim280_shm *sim280_shm_open(int create);
void sim280_now_truth(const struct sim280_shm *m, int32_t *t_centi, uint32_t *p_pa);

#endif
