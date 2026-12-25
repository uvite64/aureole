/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _OPLUS_SCHED_LATE_START_H
#define _OPLUS_SCHED_LATE_START_H

#include <linux/init.h>
#include <linux/list.h>
#include <linux/module.h>

#ifdef MODULE

#define __late_start __init
#define oplus_sched_init(fn) module_init(fn)

#else

struct oplus_sched_driver {
	const char *name;
	int (*init)(void);
	struct list_head node;
};

void oplus_sched_add_driver(struct oplus_sched_driver *driver);

/* The driver starts after the init code of the kernel was freed. */
#define __late_start

/*
 * Like module_init(), but a built-in driver starts after the modules in
 * CONFIG_OPLUS_SCHED_WAIT_MODULES. The order is the one of the Makefile.
 */
#define oplus_sched_init(fn)						\
	static struct oplus_sched_driver fn##_driver = {		\
		.name = #fn,						\
		.init = fn,						\
	};								\
	static int __init fn##_add(void)				\
	{								\
		oplus_sched_add_driver(&fn##_driver);			\
		return 0;						\
	}								\
	device_initcall(fn##_add)

#endif /* MODULE */

#endif /* _OPLUS_SCHED_LATE_START_H */
