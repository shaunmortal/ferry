// SPDX-License-Identifier: GPL-2.0
/*
 * Ferry: sysfs on QNX. Each attribute a driver publishes becomes a file at the path it has on
 * Linux (/sys/bus/iio/devices/iio:device0/in_temp_raw), served by this process as a QNX
 * resource manager. A read from offset 0 calls the attribute's show(), as sysfs does, and the
 * rest of that open file is read from the text it returned; a write calls store() with the
 * bytes written, NUL-terminated. Errors come back as the errno the driver returned.
 */
#include <ferry/kernel.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>

struct ferry_ocb;
struct ferry_file;
#define IOFUNC_OCB_T struct ferry_ocb
#define IOFUNC_ATTR_T struct ferry_file
#define RESMGR_HANDLE_T struct ferry_file
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

#define FERRY_PATH_MAX 256

struct ferry_file {
    iofunc_attr_t attr;                 /* first: the iofunc layer's view */
    struct device *dev;
    struct device_attribute *da;
    int id;                             /* resmgr_attach()'s */
    struct ferry_file *next;
};

static struct ferry_file *files;        /* every file this process serves */

struct ferry_ocb {
    iofunc_ocb_t hdr;                   /* first: the iofunc layer's view */
    ssize_t len;
    char buf[PAGE_SIZE];
};

static dispatch_t *dpp;
static resmgr_connect_funcs_t connect_funcs;
static resmgr_io_funcs_t io_funcs;
static iofunc_mount_t ferry_mount;

static struct ferry_ocb *ocb_calloc(resmgr_context_t *ctp, struct ferry_file *attr)
{
    (void)ctp;
    (void)attr;
    return calloc(1, sizeof(struct ferry_ocb));
}

static void ocb_free(struct ferry_ocb *ocb)
{
    free(ocb);
}

static iofunc_funcs_t ocb_funcs = { _IOFUNC_NFUNCS, ocb_calloc, ocb_free };

/* kernfs refuses to open for writing a file with no store(), even for root, and likewise reading */
static int ferry_open(resmgr_context_t *ctp, io_open_t *msg, struct ferry_file *f, void *extra)
{
    int ioflag = msg->connect.ioflag;

    if (((ioflag & _IO_FLAG_WR) && !f->da->store) || ((ioflag & _IO_FLAG_RD) && !f->da->show))
        return EACCES;
    return iofunc_open_default(ctp, msg, &f->attr, extra);
}

static int ferry_read(resmgr_context_t *ctp, io_read_t *msg, struct ferry_ocb *ocb)
{
    struct ferry_file *f = ocb->hdr.attr;
    size_t nbytes;
    int status = iofunc_read_verify(ctp, msg, &ocb->hdr, NULL);

    if (status != EOK)
        return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)
        return ENOSYS;
    if (ocb->hdr.offset == 0) {
        ssize_t n;

        memset(ocb->buf, 0, sizeof(ocb->buf));
        n = f->da->show(f->dev, f->da, ocb->buf);
        if (n < 0)
            return (int)-n;
        ocb->len = min_t(ssize_t, n, PAGE_SIZE);
    }
    nbytes = ocb->hdr.offset >= ocb->len ? 0 : min_t(size_t, msg->i.nbytes, (size_t)(ocb->len - ocb->hdr.offset));
    _IO_SET_READ_NBYTES(ctp, nbytes);
    SETIOV(ctp->iov, ocb->buf + ocb->hdr.offset, nbytes);
    ocb->hdr.offset += nbytes;
    return _RESMGR_NPARTS(1);
}

static int ferry_write(resmgr_context_t *ctp, io_write_t *msg, struct ferry_ocb *ocb)
{
    struct ferry_file *f = ocb->hdr.attr;
    char *buf;
    ssize_t ret;
    size_t len = msg->i.nbytes;
    int status = iofunc_write_verify(ctp, msg, &ocb->hdr, NULL);

    if (status != EOK)
        return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)
        return ENOSYS;
    if (len == 0) {
        _IO_SET_WRITE_NBYTES(ctp, 0);
        return EOK;
    }
    if (len > PAGE_SIZE)
        return E2BIG;
    buf = calloc(1, len + 1);
    if (!buf)
        return ENOMEM;
    if (resmgr_msgread(ctp, buf, len, sizeof(msg->i)) != (ssize_t)len) {
        free(buf);
        return EFAULT;
    }
    ret = f->da->store(f->dev, f->da, buf, len);
    free(buf);
    if (ret < 0)
        return (int)-ret;
    _IO_SET_WRITE_NBYTES(ctp, ret);
    return EOK;
}

/* FERRY_FIXED_PRIORITY=1, for tools/inversion_demo.py only: the driver's channel is made with
 * _NTO_CHF_FIXED_PRIORITY, so QNX does not run the driver at its client's priority */
static dispatch_t *ferry_dispatch(void)
{
    const char *fixed = getenv("FERRY_FIXED_PRIORITY");
    int chid;

    if (!fixed || strcmp(fixed, "1") != 0)
        return dispatch_create();
    chid = ChannelCreate(_NTO_CHF_DISCONNECT | _NTO_CHF_UNBLOCK | _NTO_CHF_FIXED_PRIORITY);
    return chid == -1 ? NULL : dispatch_create_channel(chid, DISPATCH_FLAG_NOLOCK);
}

static int ferry_serve_init(void)
{
    if (dpp)
        return 0;
    dpp = ferry_dispatch();
    if (!dpp)
        return -errno;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &io_funcs);
    connect_funcs.open = ferry_open;
    io_funcs.read = ferry_read;
    io_funcs.write = ferry_write;
    ferry_mount.funcs = &ocb_funcs;
    ferry_mount.conf = IOFUNC_PC_SYNC_IO;
    return 0;
}

int ferry_publish(struct device *dev, const char *dir, const char *name, struct device_attribute *da, umode_t mode)
{
    resmgr_attr_t rattr = { .nparts_max = 1, .msg_max_size = 2048 };
    struct ferry_file *f;
    char path[FERRY_PATH_MAX];
    int ret = ferry_serve_init();

    if (ret)
        return ret;
    if (!name)
        name = da->attr.name;
    if ((size_t)snprintf(path, sizeof(path), "%s/%s", dir, name) >= sizeof(path))
        return -ENAMETOOLONG;
    f = calloc(1, sizeof(*f));
    if (!f)
        return -ENOMEM;
    f->dev = dev;
    f->da = da;
    iofunc_attr_init(&f->attr, S_IFREG | (mode & 0664), NULL, NULL);
    f->attr.mount = &ferry_mount;
    f->attr.nbytes = PAGE_SIZE;         /* the size sysfs reports for every attribute */
    f->id = resmgr_attach(dpp, &rattr, path, _FTYPE_ANY, 0, &connect_funcs, &io_funcs, f);
    if (f->id == -1) {
        ret = -errno;
        fprintf(stderr, "ferry: cannot serve %s: %s\n", path, strerror(errno));
        free(f);
        return ret;
    }
    f->next = files;
    files = f;
    return 0;
}

/* The smallest N with no <dir>/<prefix>N yet, as ida_alloc() gives on Linux. Read from the
 * directory's listing, which procnto answers, not by opening each name: a driver in its own secpol
 * type may not connect to another driver's process, so a stat() there fails with EPERM, and
 * reading that as "free" put a second driver on top of the first one's files. */
int ferry_free_id(const char *dir, const char *prefix)
{
    bool taken[FERRY_MAX_ID] = { 0 };
    size_t n = strlen(prefix);
    struct dirent *e;
    DIR *d = opendir(dir);
    int id;

    if (!d)
        return errno == ENOENT ? 0 : -errno;
    while ((e = readdir(d))) {
        const char *name = e->d_name;  /* QNX declares d_name[1]: index the name, not the array */
        char *end;
        long v;

        if (strncmp(name, prefix, n) || !isdigit((unsigned char)name[n]))
            continue;
        v = strtol(name + n, &end, 10);
        if (!*end && v < FERRY_MAX_ID)
            taken[v] = true;
    }
    closedir(d);
    for (id = 0; id < FERRY_MAX_ID; id++)
        if (!taken[id])
            return id;
    return -ENOSPC;
}

/* device_create_file() */
int device_create_file(struct device *dev, const struct device_attribute *attr)
{
    if (!dev->ferry_dir)
        return -ENODEV;
    return ferry_publish(dev, dev->ferry_dir, NULL, (struct device_attribute *)attr, attr->attr.mode);
}

/* sysfs_chmod_file(): the device's file of that name takes the new permission bits, or -ENOENT.
 * ponytail: matched by device and name, not by directory; a named group's file of the same name
 * would match too, which no driver here does. */
int sysfs_chmod_file(struct kobject *kobj, const struct attribute *attr, umode_t mode)
{
    struct device *dev = kobj_to_dev(kobj);

    for (struct ferry_file *f = files; f; f = f->next) {
        if (f->dev == dev && strcmp(f->da->attr.name, attr->name) == 0) {
            f->attr.mode = (f->attr.mode & ~S_IALLUGO) | (mode & S_IALLUGO);
            return 0;
        }
    }
    return -ENOENT;
}

/*
 * After a failed probe Linux removes what the driver made (its devm-registered IIO and hwmon
 * devices go with devres_release_all()) and keeps the client: withdraw every file but its own.
 * ponytail: the ferry_file structs stay allocated; nothing has opened them before probe ends.
 */
void ferry_unpublish_except(struct device *keep)
{
    struct ferry_file **pp = &files;

    while (*pp) {
        struct ferry_file *f = *pp;

        if (f->dev != keep) {
            resmgr_detach(dpp, f->id, _RESMGR_DETACH_ALL);
            *pp = f->next;
        } else {
            pp = &f->next;
        }
    }
}

/* sysfs_create_groups(): a named group is a subdirectory; is_visible() decides each file's mode */
int ferry_publish_groups(struct device *dev, const char *dir, const struct attribute_group **groups)
{
    for (int g = 0; groups && groups[g]; g++) {
        const struct attribute_group *grp = groups[g];
        char sub[FERRY_PATH_MAX];

        if ((size_t)snprintf(sub, sizeof(sub), grp->name ? "%s/%s" : "%s", dir, grp->name) >= sizeof(sub))
            return -ENAMETOOLONG;
        for (int i = 0; grp->attrs && grp->attrs[i]; i++) {
            struct attribute *a = grp->attrs[i];
            umode_t mode = a->mode;
            int ret;

            if (grp->is_visible) {
                mode = grp->is_visible(&dev->kobj, a, i);
                if (!mode)
                    continue;
            }
            ret = ferry_publish(dev, sub, NULL, container_of(a, struct device_attribute, attr), mode);
            if (ret)
                return ret;
        }
    }
    return 0;
}

int ferry_serve(void)
{
    dispatch_context_t *ctp;

    if (ferry_serve_init())
        return -1;
    ctp = dispatch_context_alloc(dpp);
    if (!ctp)
        return -1;
    for (;;) {
        dispatch_context_t *next = dispatch_block(ctp);

        if (!next) {
            if (errno == EINTR)
                continue;
            fprintf(stderr, "ferry: dispatch_block: %s\n", strerror(errno));
            return -1;
        }
        ctp = next;
        dispatch_handler(ctp);
    }
}
