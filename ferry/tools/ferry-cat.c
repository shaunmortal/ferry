// SPDX-License-Identifier: GPL-2.0
/*
 * ferry-cat: print a driver's sysfs files in one canonical form, the same on Linux and QNX, so
 * the judge can compare them as text. One line per file, sorted by name:
 *
 *   iio/in_temp_raw<TAB>6541\n          the contents, with \n \t \\ and unprintables escaped
 *   iio/in_temp_raw<TAB>!ENXIO          the read failed: the errno, by name, not by number
 *
 *   ferry-cat [-w MS] [-s MS] [-d MS] [-W] LABEL=DIR...
 *     -w MS  wait up to MS for the first DIR to appear (a QNX driver process is still probing)
 *     -s MS  then wait MS more (some drivers refuse reads until a first conversion is done)
 *     -d MS  pause MS before each file (tools/bench.py: a driver whose cache runs out while
 *            its files are read, read at another pace)
 *     -W     then write every writable file in the DIRs back with what a read of it gives, one
 *            line each (write/LABEL<TAB>ok, or the errno), and read the DIRs once more, under
 *            after/LABEL: the drivers' store() paths, which reads alone never reach
 *
 * A LABEL=FILE prints that one file.
 *
 * Files that the Linux device core makes for every device (uevent, power/, ...) are skipped:
 * they say nothing about the driver.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef EREMOTEIO
#define EREMOTEIO 121           /* as the shim defines it */
#endif
#define READ_MAX 8192
#define POLL_MS 10

static const char *const skipped[] = {
    "uevent", "power", "subsystem", "device", "driver", "of_node", "firmware_node", "dev",
    "waiting_for_supplier", "buffer", "buffer0", "scan_elements", "trigger",
    "current_timestamp_clock", "consumers", "suppliers",
    "hwmon",                    /* a client's hwmon child: read on its own, under the hwmon label */
    NULL,
};

static const char *errno_name(int e)
{
    static char other[16];

    switch (e) {
    case EPERM: return "EPERM";
    case ENOENT: return "ENOENT";
    case EINTR: return "EINTR";
    case EIO: return "EIO";
    case ENXIO: return "ENXIO";
    case E2BIG: return "E2BIG";
    case EAGAIN: return "EAGAIN";
    case ENOMEM: return "ENOMEM";
    case EACCES: return "EACCES";
    case EFAULT: return "EFAULT";
    case EBUSY: return "EBUSY";
    case ENODEV: return "ENODEV";
    case EINVAL: return "EINVAL";
    case ENOTTY: return "ENOTTY";
    case EFBIG: return "EFBIG";
    case ENOSPC: return "ENOSPC";
    case ERANGE: return "ERANGE";
    case ENOSYS: return "ENOSYS";
    case ENODATA: return "ENODATA";
    case EPROTO: return "EPROTO";
    case EBADMSG: return "EBADMSG";
    case EOVERFLOW: return "EOVERFLOW";
    case EOPNOTSUPP: return "EOPNOTSUPP";
#if ENOTSUP != EOPNOTSUPP
    case ENOTSUP: return "EOPNOTSUPP";
#endif
    case ETIMEDOUT: return "ETIMEDOUT";
    case EREMOTEIO: return "EREMOTEIO";
    default:
        snprintf(other, sizeof(other), "E%d", e);
        return other;
    }
}

static void sleep_ms(long ms)
{
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };

    nanosleep(&ts, NULL);
}

static int is_skipped(const char *name)
{
    if (name[0] == '.' || strncmp(name, "iio:device", 10) == 0)
        return 1;
    for (int i = 0; skipped[i]; i++)
        if (strcmp(name, skipped[i]) == 0)
            return 1;
    return 0;
}

static void print_escaped(const unsigned char *s, ssize_t n)
{
    for (ssize_t i = 0; i < n; i++) {
        if (s[i] == '\n')
            fputs("\\n", stdout);
        else if (s[i] == '\t')
            fputs("\\t", stdout);
        else if (s[i] == '\\')
            fputs("\\\\", stdout);
        else if (s[i] < 0x20 || s[i] >= 0x7f)
            printf("\\x%02x", s[i]);
        else
            putchar(s[i]);
    }
}

/* the file's contents in buf: their length, or -errno */
static ssize_t read_file(const char *path, unsigned char *buf)
{
    ssize_t n = -1, total = 0;
    int fd = open(path, O_RDONLY);

    if (fd >= 0) {
        while (total < READ_MAX && (n = read(fd, buf + total, READ_MAX - (size_t)total)) > 0)
            total += n;
        /* -1 is the libc's error; anything lower is a show() result past MAX_ERRNO that the
         * Linux libc passes through as is (QNX hands it over as the errno): print it the same way */
        if (n == -1)
            n = -errno;
        close(fd);
    } else {
        n = -errno;
    }
    return n < 0 ? n : total;
}

static long pace_ms;            /* -d */

static void print_file(const char *label, const char *path)
{
    static unsigned char buf[READ_MAX];
    ssize_t n;

    sleep_ms(pace_ms);
    n = read_file(path, buf);

    printf("%s\t", label);
    if (n < 0)
        printf("!%s", errno_name((int)-n));
    else
        print_escaped(buf, n);
    putchar('\n');
}

/* -W: what the file reads, written back to it; a file that cannot be read is left alone */
static void write_back(const char *label, const char *path)
{
    static unsigned char buf[READ_MAX];
    ssize_t n = read_file(path, buf), w;
    int fd;

    if (n < 0)
        return;
    printf("write/%s\t", label);
    fd = open(path, O_WRONLY);
    if (fd < 0) {
        printf("!%s\n", errno_name(errno));
        return;
    }
    w = write(fd, buf, (size_t)n);
    if (w < 0)
        printf("!%s\n", errno_name(errno));
    else if (w < n)
        printf("short %zd of %zd\n", w, n);
    else
        printf("ok\n");
    close(fd);
}

static int writing;             /* print_dir() writes writable files back (-W) */

static void print_dir(const char *label, const char *dir, int depth)
{
    struct dirent **names;
    int n = scandir(dir, &names, NULL, alphasort);

    if (n < 0) {
        if (errno != ENOENT)        /* a device with no such directory: nothing to print */
            printf("%s\t!%s\n", label, errno_name(errno));
        return;
    }
    for (int i = 0; i < n; i++) {
        char path[1024], sub[512];
        struct stat st;

        if (!is_skipped(names[i]->d_name)) {
            snprintf(path, sizeof(path), "%s/%s", dir, names[i]->d_name);
            snprintf(sub, sizeof(sub), "%s/%s", label, names[i]->d_name);
            if (lstat(path, &st) == 0 && S_ISDIR(st.st_mode) && depth > 0)
                print_dir(sub, path, depth - 1);
            else if (lstat(path, &st) == 0 && S_ISREG(st.st_mode) && !writing)
                print_file(sub, path);
            else if (S_ISREG(st.st_mode) && (st.st_mode & S_IWUSR))
                write_back(sub, path);
        }
        free(names[i]);
    }
    free(names);
}

int main(int argc, char **argv)
{
    long wait_ms = 0, settle_ms = 0;
    int opt, write_pass = 0;

    while ((opt = getopt(argc, argv, "w:s:d:W")) != -1) {
        if (opt == 'w')
            wait_ms = strtol(optarg, NULL, 10);
        else if (opt == 's')
            settle_ms = strtol(optarg, NULL, 10);
        else if (opt == 'd')
            pace_ms = strtol(optarg, NULL, 10);
        else if (opt == 'W')
            write_pass = 1;
        else
            return 2;
    }
    for (int i = optind; i < argc; i++)
        if (!strchr(argv[i], '='))
            return 2;
    if (optind < argc) {
        struct stat st;
        const char *first = strchr(argv[optind], '=') + 1;

        for (long t = 0; t < wait_ms && stat(first, &st) != 0; t += POLL_MS)
            sleep_ms(POLL_MS);
    }
    sleep_ms(settle_ms);
    for (int i = optind; i < argc; i++) {
        char *path = strchr(argv[i], '=');
        struct stat st;

        *path++ = '\0';
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode))
            print_file(argv[i], path);
        else
            print_dir(argv[i], path, 1);
    }
    if (!write_pass)
        return 0;
    for (int pass = 0; pass < 2; pass++) {
        writing = pass == 0;
        for (int i = optind; i < argc; i++) {
            const char *path = argv[i] + strlen(argv[i]) + 1;   /* LABEL and DIR, split above */
            char label[256];
            struct stat st;

            if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode))
                continue;
            snprintf(label, sizeof(label), writing ? "%s" : "after/%s", argv[i]);
            print_dir(label, path, 1);
        }
    }
    return 0;
}
