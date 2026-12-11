/* sim280: chip model, reference compensation, truth and shared memory. See sim280.h. */
#include "sim280.h"
#include <fcntl.h>
#include <math.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define ADC_MAX ((1 << 20) - 1)

const sim280_calib SIM280_CALIB = {
    27504, 26435, -1000,
    36477, -10685, 3024, 2855, 140, -7, 15500, -14600, 6000,
};

int32_t sim280_comp_T(const sim280_calib *c, int32_t adc_T, int32_t *t_fine)
{
    int32_t var1 = ((((adc_T >> 3) - ((int32_t)c->T1 << 1))) * (int32_t)c->T2) >> 11;
    int32_t d = (adc_T >> 4) - (int32_t)c->T1;
    int32_t var2 = (((d * d) >> 12) * (int32_t)c->T3) >> 14;
    *t_fine = var1 + var2;
    return (*t_fine * 5 + 128) >> 8;
}

uint32_t sim280_comp_P(const sim280_calib *c, int32_t adc_P, int32_t t_fine)
{
    int64_t var1 = (int64_t)t_fine - 128000;
    int64_t var2 = var1 * var1 * (int64_t)c->P6;
    var2 = var2 + ((var1 * (int64_t)c->P5) * ((int64_t)1 << 17));
    var2 = var2 + ((int64_t)c->P4 * ((int64_t)1 << 35));
    var1 = ((var1 * var1 * (int64_t)c->P3) >> 8) + ((var1 * (int64_t)c->P2) * ((int64_t)1 << 12));
    var1 = ((((int64_t)1 << 47) + var1) * (int64_t)c->P1) >> 33;
    if (var1 == 0) {
        return 0;   /* avoid division by zero */
    }
    int64_t p = 1048576 - adc_P;
    p = (((p * ((int64_t)1 << 31)) - var2) * 3125) / var1;
    var1 = ((int64_t)c->P9 * (p >> 13) * (p >> 13)) >> 25;
    var2 = ((int64_t)c->P8 * p) >> 19;
    p = ((p + var1 + var2) >> 8) + ((int64_t)c->P7 << 4);
    return (uint32_t)p;
}

/* comp_T rises with adc_T: binary search for the first adc that reaches the target. */
int32_t sim280_raw_T(const sim280_calib *c, int32_t t_centi)
{
    int32_t lo = 0, hi = ADC_MAX, tf;
    while (lo < hi) {
        int32_t mid = lo + (hi - lo) / 2;
        if (sim280_comp_T(c, mid, &tf) < t_centi) lo = mid + 1; else hi = mid;
    }
    return lo;
}

/* comp_P falls as adc_P rises. */
int32_t sim280_raw_P(const sim280_calib *c, uint32_t p_pa, int32_t t_fine)
{
    uint32_t target = p_pa * 256u;
    int32_t lo = 0, hi = ADC_MAX;
    while (lo < hi) {
        int32_t mid = lo + (hi - lo) / 2;
        if (sim280_comp_P(c, mid, t_fine) > target) lo = mid + 1; else hi = mid;
    }
    return lo;
}

static void put_le16(uint8_t *r, uint16_t v) { r[0] = (uint8_t)v; r[1] = (uint8_t)(v >> 8); }

static void put_adc(uint8_t *r, int32_t adc)
{
    r[0] = (uint8_t)(adc >> 12);
    r[1] = (uint8_t)(adc >> 4);
    r[2] = (uint8_t)((adc & 0xF) << 4);
}

void sim280_reset(sim280 *s)
{
    const sim280_calib *c = &SIM280_CALIB;
    const uint16_t w[12] = {
        c->T1, (uint16_t)c->T2, (uint16_t)c->T3, c->P1, (uint16_t)c->P2, (uint16_t)c->P3,
        (uint16_t)c->P4, (uint16_t)c->P5, (uint16_t)c->P6, (uint16_t)c->P7, (uint16_t)c->P8, (uint16_t)c->P9,
    };
    uint32_t resets = s->resets;
    memset(s, 0, sizeof *s);
    s->resets = resets;
    for (int i = 0; i < 12; i++) {
        put_le16(&s->reg[SIM280_REG_CALIB + 2 * i], w[i]);
    }
    s->reg[SIM280_REG_ID] = SIM280_CHIP_ID;
    put_adc(&s->reg[SIM280_REG_DATA], 0x80000);       /* datasheet reset value */
    put_adc(&s->reg[SIM280_REG_DATA + 3], 0x80000);
}

static void write_reg(sim280 *s, uint8_t reg, uint8_t val)
{
    if (reg == SIM280_REG_RESET) {
        if (val == SIM280_RESET_KEY) {
            s->resets++;
            sim280_reset(s);
        }
    } else if (reg == SIM280_REG_CTRL || reg == SIM280_REG_CONF) {
        s->reg[reg] = val;
    }   /* every other register is read-only */
}

void sim280_write(sim280 *s, const uint8_t *buf, unsigned len)
{
    if (len == 0) {
        return;
    }
    for (unsigned i = 0; i + 1 < len; i += 2) {
        write_reg(s, buf[i], buf[i + 1]);
    }
    s->ptr = buf[0];
}

static void latch(sim280 *s, int32_t t_centi, uint32_t p_pa)
{
    const sim280_calib *c = &SIM280_CALIB;
    int32_t t_fine;
    int32_t adc_T = sim280_raw_T(c, t_centi);
    sim280_comp_T(c, adc_T, &t_fine);
    put_adc(&s->reg[SIM280_REG_DATA], sim280_raw_P(c, p_pa, t_fine));
    put_adc(&s->reg[SIM280_REG_DATA + 3], adc_T);
}

void sim280_read(sim280 *s, uint8_t *buf, unsigned len, int32_t t_centi, uint32_t p_pa)
{
    uint8_t mode = s->reg[SIM280_REG_CTRL] & 0x3;
    /* ponytail: a conversion happens at each read instead of on the standby timer; same values, no timer */
    if (mode != 0) {
        latch(s, t_centi, p_pa);
        if (mode != 3) {
            s->reg[SIM280_REG_CTRL] &= (uint8_t)~0x3;   /* forced mode: one conversion, then sleep */
        }
    }
    for (unsigned i = 0; i < len; i++) {
        buf[i] = s->reg[(uint8_t)(s->ptr + i)];
    }
    s->ptr = (uint8_t)(s->ptr + len);
}

/* Weather: about 4 Pa/s at most, so a reading a second old is still within a few Pa. */
void sim280_truth(double secs, int32_t t_off, int32_t p_off, int32_t *t_centi, uint32_t *p_pa)
{
    const double two_pi = 6.283185307179586;
    *t_centi = 2500 + (int32_t)lround(150.0 * sin(two_pi * secs / 900.0)) + t_off;
    *p_pa = (uint32_t)(100000 + lround(400.0 * sin(two_pi * secs / 600.0)) + p_off);
}

void sim280_now_truth(const struct sim280_shm *m, int32_t *t_centi, uint32_t *p_pa)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    sim280_truth((double)ts.tv_sec + ts.tv_nsec / 1e9, m->t_offset, m->p_offset, t_centi, p_pa);
}

struct sim280_shm *sim280_shm_open(int create)
{
    /* Root only: the truth is the judge's, and a driver that could write it could move it. */
    if (create) shm_unlink(SIM280_SHM);   /* a fresh object, so the mode below always applies */
    int fd = shm_open(SIM280_SHM, create ? (O_RDWR | O_CREAT | O_EXCL) : O_RDWR, 0600);
    if (fd < 0) {
        return NULL;
    }
    if (create && ftruncate(fd, sizeof(struct sim280_shm)) != 0) {
        close(fd);
        return NULL;
    }
    struct sim280_shm *m = mmap(NULL, sizeof *m, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED) {
        return NULL;
    }
    if (create) {
        memset(m, 0, sizeof *m);
        m->magic = SIM280_SHM_MAGIC;
    } else if (m->magic != SIM280_SHM_MAGIC) {
        munmap(m, sizeof *m);
        return NULL;
    }
    return m;
}
