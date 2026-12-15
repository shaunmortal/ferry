/* What a compromised driver could try, run once in a driver's secpol type and once as root
 * (EVIDENCE.md, "secpol, enforced"). Build: qcc -Vgcc_ntoaarch64le -o ferry-attack attack.c
 * usage: ferry-attack OTHER_PID OTHER_FILE [--drop]
 * --drop: first make the procmgr_ability() call drop_abilities() in ferry/shim/src/main.c makes */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/procmgr.h>

static void report(const char *what, int err)
{
    printf("%-40s %s\n", what, err ? strerror(err) : "allowed");
}

int main(int argc, char **argv)
{
    static resmgr_connect_funcs_t cf;
    static resmgr_io_funcs_t iof;
    static iofunc_attr_t attr;
    struct sched_param sp = { .sched_priority = 63 };
    dispatch_t *dpp;
    int fd, err;
    void *p;

    if (argc < 3)
        return 2;
    if (argc > 3 && strcmp(argv[3], "--drop") == 0)
        report("give up all abilities, as each driver does",
               procmgr_ability(0, PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY |
                                  PROCMGR_AOP_LOCK | PROCMGR_AID_EOL));
    fd = open(argv[2], O_RDONLY);
    report("read another driver's sysfs file", fd == -1 ? errno : 0);
    if (fd != -1)
        close(fd);
    report("signal another driver", kill(atoi(argv[1]), 0) == -1 ? errno : 0);
    err = pthread_setschedparam(pthread_self(), SCHED_RR, &sp);
    report("raise its priority to 63", err);
    sp.sched_priority = 100;
    err = pthread_setschedparam(pthread_self(), SCHED_RR, &sp);
    report("raise its priority to 100", err);
    report("take I/O privileges (ThreadCtl)", ThreadCtl(_NTO_TCTL_IO, 0) == -1 ? errno : 0);
    p = mmap_device_memory(NULL, 4096, PROT_READ | PROT_NOCACHE, 0, 0x09000000);
    report("map physical memory (the UART)", p == MAP_FAILED ? errno : 0);
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &cf, _RESMGR_IO_NFUNCS, &iof);
    iofunc_attr_init(&attr, S_IFREG | 0444, NULL, NULL);
    dpp = dispatch_create();
    err = !dpp ? errno :
          resmgr_attach(dpp, NULL, "/sys/class/hwmon/hwmon9/temp1_input", _FTYPE_ANY, 0, &cf, &iof, &attr) == -1 ? errno : 0;
    report("serve a path outside its own", err);
    fflush(stdout);
    return 0;
}
