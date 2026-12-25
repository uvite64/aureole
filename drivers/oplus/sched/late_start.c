// SPDX-License-Identifier: GPL-2.0-only
/*
 * Start the built-in scheduler drivers after the modules of the SoC vendor.
 *
 * Both use the same vendor hooks, which are called in the order in which they
 * were registered. The last one decides, for example on which CPU a task
 * wakes up.
 */

#define pr_fmt(fmt) "oplus_sched: " fmt

#include <linux/bits.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/notifier.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/workqueue.h>

#include "late_start.h"

/* Only the initcalls add to it, and they run one after another. */
static LIST_HEAD(drivers);

/* A bit for each module in the list which is not loaded yet */
static unsigned long missing;
static DEFINE_SPINLOCK(missing_lock);

void __init oplus_sched_add_driver(struct oplus_sched_driver *driver)
{
	list_add_tail(&driver->node, &drivers);
}

static void start_drivers(void)
{
	struct oplus_sched_driver *driver;
	int ret;

	list_for_each_entry(driver, &drivers, node) {
		ret = driver->init();
		if (ret) {
			/* the next ones depend on it */
			pr_err("%s failed: %d\n", driver->name, ret);
			return;
		}
	}
	pr_info("started\n");
}

static void late_start_work(struct work_struct *work)
{
	start_drivers();
}
static DECLARE_WORK(late_start, late_start_work);

/* The bits of the modules with this name, or of all modules without one */
static unsigned long module_bits(const char *name)
{
	const char *p = skip_spaces(CONFIG_OPLUS_SCHED_WAIT_MODULES);
	unsigned long bits = 0;
	int i;

	for (i = 0; *p && i < BITS_PER_LONG; i++) {
		size_t len = strcspn(p, " ");

		if (!name || (strlen(name) == len && !strncmp(p, name, len)))
			bits |= BIT(i);
		p = skip_spaces(p + len);
	}
	return bits;
}

static int late_start_notify(struct notifier_block *nb, unsigned long state,
			     void *data)
{
	struct module *mod = data;
	unsigned long bits;

	/* A module registers its hooks before it is live. */
	if (state != MODULE_STATE_LIVE && state != MODULE_STATE_GOING)
		return NOTIFY_DONE;

	bits = module_bits(mod->name);
	if (!bits)
		return NOTIFY_DONE;

	spin_lock(&missing_lock);
	if (missing) {
		if (state == MODULE_STATE_LIVE)
			missing &= ~bits;
		else
			missing |= bits;
		/* the module which is being loaded does not have to wait */
		if (!missing)
			schedule_work(&late_start);
	}
	spin_unlock(&missing_lock);

	return NOTIFY_OK;
}

static struct notifier_block late_start_nb = {
	.notifier_call = late_start_notify,
};

static int __init late_start_init(void)
{
	missing = module_bits(NULL);
	if (!missing) {
		start_drivers();
		return 0;
	}

	pr_info("waiting for %s\n", CONFIG_OPLUS_SCHED_WAIT_MODULES);
	return register_module_notifier(&late_start_nb);
}
late_initcall(late_start_init);
