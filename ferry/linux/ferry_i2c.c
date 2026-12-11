// SPDX-License-Identifier: GPL-2.0
/*
 * ferry_i2c: an I2C adapter whose chips are served by the shared fchip model
 * (../chip/fchip.c), the Linux side of Ferry's differential test. Real Linux
 * drivers bind to these chips exactly as on a real bus; the QNX side serves the
 * same model, so both put identical bytes on the bus.
 *
 * debugfs (/sys/kernel/debug/ferry/):
 *   bus          adapter number, as text
 *   chip-0xNN    the chip's state image (binary; a write sets it and resets the pointer)
 *   log          one line per message: "w 40 e3", "r 40 66 34", "n 40" (NAK);
 *                writing anything clears it
 */
#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/debugfs.h>
#include <linux/fs.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include "fchip.h"

#define MAX_CHIPS 8
#define LOG_SIZE (256 * 1024)
#define OVERFLOW_LINE "overflow\n"

static char *chips = "";
module_param(chips, charp, 0444);
MODULE_PARM_DESC(chips, "chips on the bus, e.g. 0x40:byte,0x48:word,0x4c:stub (up to 8)");

static DEFINE_MUTEX(ferry_lock);	/* guards fchips[], scratch, the log */
static struct fchip fchips[MAX_CHIPS];
static unsigned int nfchips;
static u8 scratch[FCHIP_STATE_MAX];
static char *log_buf;
static size_t log_len;
static bool log_full;
static struct dentry *ferry_dir;
static char bus_text[16];
static struct debugfs_blob_wrapper bus_blob;

static struct fchip *find_chip(u16 addr)
{
	unsigned int i;

	for (i = 0; i < nfchips; i++)
		if (fchips[i].addr == addr)
			return &fchips[i];
	return NULL;
}

/* Caller holds ferry_lock. */
static void log_msg(char dir, u16 addr, const u8 *buf, u16 len)
{
	size_t need = 8 + 3 * (size_t)len;	/* "w 40" + " xx" per byte + "\n" + NUL, with slack */
	char *p = log_buf + log_len;
	u16 i;

	if (log_full)
		return;
	if (log_len + need > LOG_SIZE - sizeof(OVERFLOW_LINE)) {
		memcpy(p, OVERFLOW_LINE, strlen(OVERFLOW_LINE));
		log_len += strlen(OVERFLOW_LINE);
		log_full = true;
		return;
	}
	p += sprintf(p, "%c %02x", dir, addr);
	for (i = 0; i < len; i++)
		p += sprintf(p, " %02x", buf[i]);
	*p++ = '\n';
	log_len = p - log_buf;
}

static int ferry_xfer(struct i2c_adapter *adap, struct i2c_msg *msgs, int num)
{
	int i, ret = num;

	mutex_lock(&ferry_lock);
	for (i = 0; i < num; i++) {
		struct i2c_msg *m = &msgs[i];
		struct fchip *c = (m->flags & I2C_M_TEN) ? NULL : find_chip(m->addr);

		if (!c) {
			log_msg('n', m->addr, NULL, 0);
			ret = -ENXIO;
			break;
		}
		if (m->flags & I2C_M_RECV_LEN) {
			ret = -EOPNOTSUPP;
			break;
		}
		if (m->flags & I2C_M_RD) {
			fchip_read(c, m->buf, m->len);
			log_msg('r', m->addr, m->buf, m->len);
		} else {
			fchip_write(c, m->buf, m->len);
			log_msg('w', m->addr, m->buf, m->len);
		}
	}
	mutex_unlock(&ferry_lock);
	return ret;
}

static u32 ferry_func(struct i2c_adapter *adap)
{
	return I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL;
}

static const struct i2c_algorithm ferry_algo = {
	.master_xfer = ferry_xfer,
	.functionality = ferry_func,
};

static struct i2c_adapter ferry_adap = {
	.owner = THIS_MODULE,
	.algo = &ferry_algo,
	.name = "ferry",
};

static ssize_t chip_read(struct file *f, char __user *ubuf, size_t count, loff_t *ppos)
{
	struct fchip *c = f->private_data;
	unsigned int size = fchip_state_size(c);
	ssize_t ret;

	mutex_lock(&ferry_lock);
	fchip_get_state(c, scratch, size);
	ret = simple_read_from_buffer(ubuf, count, ppos, scratch, size);
	mutex_unlock(&ferry_lock);
	return ret;
}

/* The whole image (or a prefix of it) in one write at offset 0. */
static ssize_t chip_write(struct file *f, const char __user *ubuf, size_t count, loff_t *ppos)
{
	struct fchip *c = f->private_data;

	if (*ppos != 0 || count > fchip_state_size(c))
		return -EINVAL;
	mutex_lock(&ferry_lock);
	if (copy_from_user(scratch, ubuf, count)) {
		mutex_unlock(&ferry_lock);
		return -EFAULT;
	}
	fchip_set_state(c, scratch, count);
	mutex_unlock(&ferry_lock);
	*ppos += count;
	return count;
}

static const struct file_operations chip_fops = {
	.owner = THIS_MODULE,
	.open = simple_open,
	.read = chip_read,
	.write = chip_write,
	.llseek = default_llseek,
};

static ssize_t log_read(struct file *f, char __user *ubuf, size_t count, loff_t *ppos)
{
	ssize_t ret;

	mutex_lock(&ferry_lock);
	ret = simple_read_from_buffer(ubuf, count, ppos, log_buf, log_len);
	mutex_unlock(&ferry_lock);
	return ret;
}

static ssize_t log_write(struct file *f, const char __user *ubuf, size_t count, loff_t *ppos)
{
	mutex_lock(&ferry_lock);
	log_len = 0;
	log_full = false;
	mutex_unlock(&ferry_lock);
	return count;
}

static const struct file_operations log_fops = {
	.owner = THIS_MODULE,
	.read = log_read,
	.write = log_write,
	.llseek = default_llseek,
};

/* One "0xNN:byte" or "0xNN:word" item; item is modified. */
static int add_chip(char *item)
{
	char *mode = strchr(item, ':');
	u8 addr;
	u8 m;

	if (!mode)
		goto bad;
	*mode++ = '\0';
	if (kstrtou8(item, 0, &addr) || addr > 0x7f)
		goto bad;
	if (!strcmp(mode, "byte"))
		m = FCHIP_BYTE;
	else if (!strcmp(mode, "word"))
		m = FCHIP_WORD;
	else if (!strcmp(mode, "stub"))
		m = FCHIP_STUB;
	else
		goto bad;
	if (nfchips == MAX_CHIPS) {
		pr_err("more than %d chips\n", MAX_CHIPS);
		return -EINVAL;
	}
	if (find_chip(addr)) {
		pr_err("chip 0x%02x given twice\n", addr);
		return -EINVAL;
	}
	fchip_init(&fchips[nfchips++], addr, m);
	return 0;
bad:
	pr_err("bad chip '%s:%s', want 0xNN:byte, 0xNN:word or 0xNN:stub\n", item, mode ? mode : "");
	return -EINVAL;
}

static int parse_chips(void)
{
	char *copy = kstrdup(chips, GFP_KERNEL);
	char *rest = copy;
	char *item;
	int ret = 0;

	if (!copy)
		return -ENOMEM;
	while (!ret && (item = strsep(&rest, ",")))
		if (*item)
			ret = add_chip(item);
	kfree(copy);
	return ret;
}

static void create_debugfs(void)
{
	char name[16];
	unsigned int i;

	ferry_dir = debugfs_create_dir("ferry", NULL);
	bus_blob.data = bus_text;
	bus_blob.size = scnprintf(bus_text, sizeof(bus_text), "%d\n", ferry_adap.nr);
	debugfs_create_blob("bus", 0444, ferry_dir, &bus_blob);
	for (i = 0; i < nfchips; i++) {
		snprintf(name, sizeof(name), "chip-0x%02x", fchips[i].addr);
		debugfs_create_file(name, 0600, ferry_dir, &fchips[i], &chip_fops);
	}
	debugfs_create_file("log", 0600, ferry_dir, NULL, &log_fops);
}

static int __init ferry_init(void)
{
	int ret = parse_chips();

	if (ret)
		return ret;
	log_buf = vmalloc(LOG_SIZE);
	if (!log_buf)
		return -ENOMEM;
	/* bus 1, as on QNX (/sys/bus/i2c/devices/1-<addr>): drivers that name themselves after
	 * their client (si7020: "1-0040") then print the same name on both sides */
	ferry_adap.nr = 1;
	ret = i2c_add_numbered_adapter(&ferry_adap);
	if (ret) {
		vfree(log_buf);
		return ret;
	}
	create_debugfs();
	pr_info("i2c-%d with %u chips\n", ferry_adap.nr, nfchips);
	return 0;
}

static void __exit ferry_exit(void)
{
	debugfs_remove_recursive(ferry_dir);
	i2c_del_adapter(&ferry_adap);
	vfree(log_buf);
}

module_init(ferry_init);
module_exit(ferry_exit);
MODULE_DESCRIPTION("Ferry: I2C adapter serving simulated chips from the shared fchip model");
MODULE_LICENSE("GPL");
