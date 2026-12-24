// SPDX-License-Identifier: GPL-2.0-only
/*
 * /proc/oplus_mem, the directory which the OPLUS memory drivers share
 */

#include <linux/module.h>
#include <linux/proc_fs.h>

#include "oplus_mem_proc.h"

struct proc_dir_entry *oplus_mem_proc_dir;
EXPORT_SYMBOL_GPL(oplus_mem_proc_dir);

static int __init oplus_mem_proc_init(void)
{
	oplus_mem_proc_dir = proc_mkdir("oplus_mem", NULL);
	if (!oplus_mem_proc_dir)
		return -ENOMEM;

	return 0;
}

static void __exit oplus_mem_proc_exit(void)
{
	proc_remove(oplus_mem_proc_dir);
}

subsys_initcall(oplus_mem_proc_init);
module_exit(oplus_mem_proc_exit);

MODULE_DESCRIPTION("procfs directory of the OPLUS memory drivers");
MODULE_LICENSE("GPL v2");
