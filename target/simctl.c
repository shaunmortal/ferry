/*
 * simctl: inspect the simulated chip and inject faults.
 *
 *   simctl show            truth now, faults, bus counters
 *   simctl nak on|off      the chip stops / resumes acknowledging on the bus
 *   simctl step <pa>       the real pressure jumps by <pa> (weather, not a fault)
 *   simctl clear           remove every fault and offset
 *   simctl json            the same as show, as one JSON object (for the dashboard)
 */
#include "sim280.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char *argv[])
{
    struct sim280_shm *m = sim280_shm_open(0);
    if (m == NULL) {
        fprintf(stderr, "simctl: no %s (is i2c-sim running?)\n", SIM280_SHM);
        return 2;
    }
    const char *cmd = argc > 1 ? argv[1] : "show";
    if (strcmp(cmd, "nak") == 0 && argc == 3) {
        if (strcmp(argv[2], "on") == 0) m->fault |= SIM280_FAULT_NAK;
        else m->fault &= ~SIM280_FAULT_NAK;
    } else if (strcmp(cmd, "step") == 0 && argc == 3) {
        m->p_offset += (int32_t)strtol(argv[2], NULL, 10);
    } else if (strcmp(cmd, "clear") == 0) {
        m->fault = 0;
        m->p_offset = 0;
        m->t_offset = 0;
    } else if (strcmp(cmd, "json") == 0) {
        int32_t t;
        uint32_t p;
        sim280_now_truth(m, &t, &p);
        printf("{\"truth_pa\":%u,\"truth_centi_c\":%d,\"nak\":%d,\"offset_pa\":%d,"
               "\"reads\":%llu,\"writes\":%llu,\"resets\":%llu}\n",
               p, t, (m->fault & SIM280_FAULT_NAK) ? 1 : 0, m->p_offset, (unsigned long long)m->reads,
               (unsigned long long)m->writes, (unsigned long long)m->resets);
        return 0;
    } else if (strcmp(cmd, "show") != 0) {
        fprintf(stderr, "usage: simctl show | json | nak on|off | step <pa> | clear\n");
        return 2;
    }
    int32_t t;
    uint32_t p;
    sim280_now_truth(m, &t, &p);
    printf("truth %.2f hPa %.2f C | nak %s, offset %+d Pa | bus reads %llu writes %llu resets %llu\n",
           p / 100.0, t / 100.0, (m->fault & SIM280_FAULT_NAK) ? "on" : "off", m->p_offset,
           (unsigned long long)m->reads, (unsigned long long)m->writes, (unsigned long long)m->resets);
    return 0;
}
