/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Ferry: the part of Linux's regulator driver interface that a driver needs to describe its
 * regulators. The shim has no regulator framework (no CONFIG_REGULATOR), so code that registers
 * one is compiled out, as on a kernel built without it: the PMBus core then registers none.
 */
#ifndef _FERRY_LINUX_REGULATOR_DRIVER_H
#define _FERRY_LINUX_REGULATOR_DRIVER_H

#include <linux/regulator/consumer.h>

struct module;
struct regulator_dev;
struct regulator_ops;

enum regulator_type {
	REGULATOR_VOLTAGE,
	REGULATOR_CURRENT,
};

struct regulator_desc {
	const char *name;
	const char *supply_name;
	const char *of_match;
	bool of_match_full_name;
	const char *regulators_node;
	int id;
	unsigned int n_voltages;
	const struct regulator_ops *ops;
	enum regulator_type type;
	struct module *owner;
	unsigned int min_uV;
	unsigned int uV_step;
};

/* include/uapi/regulator/regulator.h and include/linux/regulator/consumer.h: what a driver reports */
#define REGULATOR_EVENT_UNDER_VOLTAGE		0x01
#define REGULATOR_EVENT_OVER_CURRENT		0x02
#define REGULATOR_EVENT_REGULATION_OUT		0x04
#define REGULATOR_EVENT_FAIL			0x08
#define REGULATOR_EVENT_OVER_TEMP		0x10
#define REGULATOR_EVENT_UNDER_VOLTAGE_WARN	0x2000
#define REGULATOR_EVENT_OVER_CURRENT_WARN	0x4000
#define REGULATOR_EVENT_OVER_VOLTAGE_WARN	0x8000
#define REGULATOR_EVENT_OVER_TEMP_WARN		0x10000
#define REGULATOR_ERROR_UNDER_VOLTAGE		BIT(1)
#define REGULATOR_ERROR_OVER_CURRENT		BIT(2)
#define REGULATOR_ERROR_REGULATION_OUT		BIT(3)
#define REGULATOR_ERROR_FAIL			BIT(4)
#define REGULATOR_ERROR_OVER_TEMP		BIT(5)
#define REGULATOR_ERROR_UNDER_VOLTAGE_WARN	BIT(6)
#define REGULATOR_ERROR_OVER_CURRENT_WARN	BIT(7)
#define REGULATOR_ERROR_OVER_VOLTAGE_WARN	BIT(8)
#define REGULATOR_ERROR_OVER_TEMP_WARN		BIT(9)

#endif
