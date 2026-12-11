// SPDX-License-Identifier: GPL-2.0
/*
 * Ferry: one Linux I2C driver as one QNX process.
 *
 *   ferry-si7020 -b /dev/i2c9 -a 0x40 [-n si7020] [-B 1] [-o FILE]
 *
 * does what `echo si7020 0x40 > /sys/bus/i2c/devices/i2c-1/new_device` does on Linux: makes
 * the client 1-0040 on the bus, matches it against the driver's id table, calls probe(), and
 * then serves the files probe published until the process is stopped. -B is the Linux bus
 * number, used only in the client's name (1-0040). A failed probe ends the process with the
 * driver's error. -o FILE gets one line once probe is over, "bound" or "failed", for a script
 * that must not read the files too early.
 *
 * Once probe is over the process gives up every QNX ability, root's included, for good: from
 * then on the driver can talk to its bus and answer reads of its own files, and nothing else.
 */
#include <ferry/kernel.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/procmgr.h>

int ferry_serve(void);

/* The status file appears whole: written under another name, then renamed, since whoever
 * waits for it (ferry-cat -w, SLM) reads it as soon as it exists. */
static void report(const char *file, const char *status)
{
    char tmp[PATH_MAX];
    FILE *f;
    int failed;

    if (!file)
        return;
    snprintf(tmp, sizeof(tmp), "%s.new", file);
    f = fopen(tmp, "w");
    failed = !f || fprintf(f, "%s\n", status) < 0;
    if ((f && fclose(f) != 0) || failed || rename(tmp, file) != 0)
        fprintf(stderr, "ferry: cannot write %s: %s\n", file, strerror(errno));
}

static int drop_abilities(void)
{
    int err = procmgr_ability(0, PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY |
                                 PROCMGR_AOP_LOCK | PROCMGR_AID_EOL);

    if (err != EOK)
        fprintf(stderr, "ferry: cannot give up abilities: %s\n", strerror(err));
    return err;
}

static void usage(const char *prog)
{
    fprintf(stderr, "usage: %s -b /dev/i2cN -a ADDR [-n NAME] [-B LINUX_BUS] [-o FILE]\n", prog);
    exit(2);
}

static unsigned long parse_number(const char *s, const char *prog)
{
    char *end;
    unsigned long v = strtoul(s, &end, 0);

    if (*s == '\0' || *end != '\0')
        usage(prog);
    return v;
}

/* Set by module_i2c_driver() (a strong definition) or by i2c_add_driver() from a module_init(). */
struct i2c_driver *ferry_i2c_driver __attribute__((weak));

int main(int argc, char **argv)
{
    static struct i2c_adapter adap;
    static struct i2c_client client;
    struct i2c_driver *drv = ferry_i2c_driver;
    const char *bus = NULL, *status_file = NULL;
    const char *name;
    unsigned long addr = 0, linux_bus = 1;
    char dir[64];
    int opt, ret;

    if (!drv) {
        fprintf(stderr, "ferry: the driver registered no i2c driver\n");
        return 1;
    }
    name = drv->id_table ? drv->id_table[0].name : drv->driver.name;

    while ((opt = getopt(argc, argv, "b:a:n:B:o:")) != -1) {
        switch (opt) {
        case 'b': bus = optarg; break;
        case 'a': addr = parse_number(optarg, argv[0]); break;
        case 'n': name = optarg; break;
        case 'B': linux_bus = parse_number(optarg, argv[0]); break;
        case 'o': status_file = optarg; break;
        default: usage(argv[0]);
        }
    }
    if (!bus || addr == 0 || addr > 0x7f || strlen(name) >= I2C_NAME_SIZE)
        usage(argv[0]);

    adap.fd = open(bus, O_RDWR);
    if (adap.fd < 0) {
        fprintf(stderr, "%s: cannot open %s: %s\n", argv[0], bus, strerror(errno));
        return 1;
    }
    adap.nr = (int)linux_bus;
    snprintf(adap.name, sizeof(adap.name), "%s", bus);
    snprintf(adap.dev.name, sizeof(adap.dev.name), "i2c-%d", adap.nr);
    client.addr = (unsigned short)addr;
    client.adapter = &adap;
    snprintf(client.name, sizeof(client.name), "%s", name);
    snprintf(client.dev.name, sizeof(client.dev.name), "%d-%04lx", adap.nr, addr);
    client.dev.parent = &adap.dev;
    client.dev.driver = &drv->driver;

    /* i2c_device_match(): a client neither the OF table nor the id table names is not this driver's */
    if (!i2c_of_match_device(drv->driver.of_match_table, &client) && !i2c_match_id(drv->id_table, &client)) {
        fprintf(stderr, "%s: %s is not in the %s driver's id or OF tables\n", argv[0], name, drv->driver.name);
        return 1;
    }
    /* i2c_new_client_device(): the client and its core attributes exist before any probe */
    snprintf(dir, sizeof(dir), "/sys/bus/i2c/devices/%s", dev_name(&client.dev));
    client.dev.ferry_dir = dir;
    if (ferry_i2c_publish_client(&client, dir)) {
        report(status_file, "failed");      /* e.g. secpol refuses the paths: say so, do not leave -o waiting */
        return 1;
    }
    ret = drv->probe(&client);
    if (ret) {
        fprintf(stderr, "%s %s: probe with driver %s failed with error %d\n",
                drv->driver.name, dev_name(&client.dev), drv->driver.name, ret);
        /* really_probe(): undo what probe set up; the client stays, unbound, as on Linux */
        devres_release_all(&client.dev);
        ferry_unpublish_except(&client.dev);
        report(status_file, "failed");
        if (drop_abilities() != EOK)
            return 1;
        return ferry_serve() ? 1 : 0;
    }
    if (drv->driver.dev_groups && ferry_publish_groups(&client.dev, dir, drv->driver.dev_groups)) {
        report(status_file, "failed");
        return 1;
    }
    /* __driver_probe_device(): pm_request_idle() once probe is done, then let pm_wq run it */
    pm_request_idle(&client.dev);
    ferry_pm_settle(&client.dev);
    if (drop_abilities() != EOK) {
        report(status_file, "failed");
        return 1;
    }
    report(status_file, "bound");
    fprintf(stderr, "%s: %s bound to %s at 0x%02lx\n", argv[0], drv->driver.name, bus, addr);
    return ferry_serve() ? 1 : 0;
}
