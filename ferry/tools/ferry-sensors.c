// SPDX-License-Identifier: GPL-2.0
/*
 * ferry-sensors: every hwmon and IIO reading in the system, in SI units, the way lm-sensors'
 * `sensors` shows hwmon on Linux. It reads only the Linux sysfs ABI (Documentation/ABI/testing/
 * sysfs-class-hwmon and sysfs-bus-iio), so the same source builds and runs on Linux and on QNX
 * with Ferry, and prints the same thing on both.
 *
 *   ferry-sensors
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define HWMON "/sys/class/hwmon"
#define IIO "/sys/bus/iio/devices"

/* hwmon: <type><n>_input in a fixed unit (sysfs-class-hwmon) */
static const struct { const char *type, *unit; double div; } hwmon_units[] = {
    { "temp", "C", 1000 }, { "in", "V", 1000 }, { "curr", "A", 1000 }, { "power", "W", 1e6 },
    { "energy", "J", 1e6 }, { "humidity", "%RH", 1000 }, { "fan", "RPM", 1 },
};

/* IIO: what (raw + offset) * scale, or _input, is in (sysfs-bus-iio) */
static const struct { const char *type, *unit; double div; } iio_units[] = {
    { "temp", "C", 1000 }, { "humidityrelative", "%RH", 1000 }, { "pressure", "kPa", 1 },
    { "illuminance", "lux", 1 }, { "accel", "m/s^2", 1 }, { "anglvel", "rad/s", 1 },
    { "magn", "gauss", 1 }, { "voltage", "V", 1000 }, { "current", "A", 1000 },
    { "resistance", "ohm", 1 }, { "distance", "m", 1 }, { "concentration", "%", 1 },
    { "intensity", "", 1 }, { "proximity", "", 1 },     /* counts, no unit */
};

/* the file's first line, without its newline; -errno if it cannot be read */
static int read_line(const char *dir, const char *file, char *buf, size_t len)
{
    char path[512];
    ssize_t n;
    int fd;

    snprintf(path, sizeof(path), "%s/%s", dir, file);
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return -errno;
    n = read(fd, buf, len - 1);
    if (n < 0) {
        int err = -errno;
        close(fd);
        return err;
    }
    close(fd);
    buf[n] = '\0';
    buf[strcspn(buf, "\n")] = '\0';
    return 0;
}

static int read_number(const char *dir, const char *file, double *val)
{
    char buf[64], *end;
    int err = read_line(dir, file, buf, sizeof(buf));

    if (err)
        return err;
    *val = strtod(buf, &end);
    return end == buf ? -EINVAL : 0;
}

static int has_suffix(const char *s, const char *suffix)
{
    size_t a = strlen(s), b = strlen(suffix);
    return a > b && strcmp(s + a - b, suffix) == 0;
}

/* sorted entries of a directory, so both systems print in the same order */
static int entries(const char *dir, struct dirent ***list)
{
    return scandir(dir, list, NULL, alphasort);
}

static void free_entries(struct dirent **list, int n)
{
    while (n > 0)
        free(list[--n]);
    free(list);
}

static void print_value(const char *label, double v, const char *unit)
{
    printf("  %-28s %+12.3f %s\n", label, v, unit);
}

static void print_error(const char *label, int err)
{
    printf("  %-28s (%s)\n", label, strerror(-err));
}

static void hwmon_device(const char *dir, const char *dev)
{
    struct dirent **f;
    char name[64] = "?";
    int n = entries(dir, &f);

    read_line(dir, "name", name, sizeof(name));
    printf("%s-%s\n", name, dev);
    for (int i = 0; i < n; i++) {
        const char *file = f[i]->d_name;
        for (size_t u = 0; u < sizeof(hwmon_units) / sizeof(hwmon_units[0]); u++) {
            size_t t = strlen(hwmon_units[u].type);
            char chan[64], label[96];
            double v;
            int err;

            if (strncmp(file, hwmon_units[u].type, t) || file[t] < '0' || file[t] > '9' ||
                !has_suffix(file, "_input"))
                continue;
            snprintf(chan, sizeof(chan), "%.*s", (int)(strlen(file) - strlen("_input")), file);
            snprintf(label, sizeof(label), "%s_label", chan);
            if (read_line(dir, label, label, sizeof(label)))
                snprintf(label, sizeof(label), "%s", chan);
            err = read_number(dir, file, &v);
            if (err)
                print_error(label, err);
            else
                print_value(label, v / hwmon_units[u].div, hwmon_units[u].unit);
        }
    }
    free_entries(f, n);
}

/* the channel's own attribute, or else the one its type shares: in_accel_x_scale, in_accel_scale */
static int iio_attr(const char *dir, const char *chan, const char *type, const char *attr, double *val)
{
    char file[128];

    snprintf(file, sizeof(file), "%s_%s", chan, attr);
    if (read_number(dir, file, val) == 0)
        return 0;
    snprintf(file, sizeof(file), "in_%s_%s", type, attr);
    return read_number(dir, file, val);
}

static void iio_channel(const char *dir, const char *file)
{
    int processed = has_suffix(file, "_input");
    char chan[96], type[64];
    double v, scale = 1, offset = 0;
    int err;

    snprintf(chan, sizeof(chan), "%.*s", (int)(strlen(file) - strlen(processed ? "_input" : "_raw")), file);
    snprintf(type, sizeof(type), "%.*s", (int)strcspn(chan + 3, "0123456789_"), chan + 3);
    for (size_t u = 0; u < sizeof(iio_units) / sizeof(iio_units[0]); u++) {
        if (strcmp(type, iio_units[u].type))
            continue;
        err = read_number(dir, file, &v);
        if (err) {
            print_error(chan, err);
            return;
        }
        if (!processed) {
            iio_attr(dir, chan, type, "offset", &offset);
            iio_attr(dir, chan, type, "scale", &scale);
            v = (v + offset) * scale;
        }
        print_value(chan, v / iio_units[u].div, iio_units[u].unit);
        return;
    }
}

static void iio_device(const char *dir, const char *dev)
{
    struct dirent **f;
    char name[64] = "?";
    int n = entries(dir, &f);

    read_line(dir, "name", name, sizeof(name));
    printf("%s-%s\n", name, dev);
    for (int i = 0; i < n; i++) {
        const char *file = f[i]->d_name;
        if (!strncmp(file, "in_", 3) && (has_suffix(file, "_raw") || has_suffix(file, "_input")))
            iio_channel(dir, file);
    }
    free_entries(f, n);
}

static int each_device(const char *root, const char *prefix, void (*show)(const char *, const char *))
{
    struct dirent **d;
    int n = entries(root, &d), shown = 0;

    for (int i = 0; i < n; i++) {
        char dir[512];
        if (strncmp(d[i]->d_name, prefix, strlen(prefix)))
            continue;
        snprintf(dir, sizeof(dir), "%s/%s", root, d[i]->d_name);
        show(dir, d[i]->d_name);
        printf("\n");
        shown++;
    }
    if (n >= 0)
        free_entries(d, n);
    return shown;
}

int main(void)
{
    int shown = each_device(HWMON, "hwmon", hwmon_device) + each_device(IIO, "iio:device", iio_device);

    if (!shown) {
        fprintf(stderr, "ferry-sensors: no hwmon or IIO devices under %s or %s\n", HWMON, IIO);
        return 1;
    }
    return 0;
}
