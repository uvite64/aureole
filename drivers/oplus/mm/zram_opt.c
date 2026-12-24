// SPDX-License-Identifier: GPL-2.0-only
/*
 * balance_anon_file_reclaim
 * Additions taken from modifications to drivers/soc/qcom/mem-hooks.c
 * as of commit 3d2c3049d26e soc: qcom: mem-hooks: install balance_anon_file_reclaim
 *
 * Copyright (C) 2020-2022 Oplus. All rights reserved.
 */

#define pr_fmt(fmt) "zram_opt: " fmt

#include <linux/module.h>
#include <linux/types.h>
#include <trace/hooks/vmscan.h>
#include <linux/swap.h>
#include <linux/proc_fs.h>

#include "oplus_mem_proc.h"

static int g_direct_swappiness = 60;
static int g_swappiness = 160;

#define PARA_BUF_LEN 256
static int g_hybridswapd_swappiness = 200;
static struct proc_dir_entry *para_entry;

static int g_kswapd_pid = -1;
#define KSWAPD_COMM "kswapd0"

static int g_kcompactd_pid = -1;
#define KCOMPACTD_COMM "kcompactd0"

static void zo_set_swappiness(void *data, int *swappiness)
{
	if (current_is_kswapd()) {
		*swappiness = g_swappiness;
	} else
		*swappiness = g_direct_swappiness;

	return;
}

static void zo_set_inactive_ratio(void *data, unsigned long *inactive_ratio, int file)
{
	if (file)
		*inactive_ratio = min(2UL, *inactive_ratio);
	else
		*inactive_ratio = 1;

	return;
}

static int register_zram_opt_vendor_hooks(void)
{
	int ret = 0;

	ret = register_trace_android_vh_tune_swappiness(zo_set_swappiness, NULL);
	if (ret != 0) {
		pr_err("register_trace_android_vh_set_swappiness failed! ret=%d\n", ret);
		return ret;
	}

	ret = register_trace_android_vh_tune_inactive_ratio(zo_set_inactive_ratio, NULL);
	if (ret != 0) {
		pr_err("register_trace_android_vh_tune_inactive_ratio failed! ret=%d\n", ret);
		goto err_swappiness;
	}

	return 0;

err_swappiness:
	unregister_trace_android_vh_tune_swappiness(zo_set_swappiness, NULL);
	tracepoint_synchronize_unregister();
	return ret;
}

static void unregister_zram_opt_vendor_hooks(void)
{
	unregister_trace_android_vh_tune_swappiness(zo_set_swappiness, NULL);
	unregister_trace_android_vh_tune_inactive_ratio(zo_set_inactive_ratio, NULL);

	/* wait for the probes which are still running */
	tracepoint_synchronize_unregister();
}

static inline bool debug_get_val(char *buf, char *token, unsigned long *val)
{
	int ret = -EINVAL;
	char *str = strstr(buf, token);

	if (!str)
		return ret;

	ret = kstrtoul(str + strlen(token), 0, val);
	if (ret)
		return -EINVAL;

	if (*val > 200) {
		pr_err("%lu is invalid\n", *val);
		return -EINVAL;
	}

	return 0;
}

static ssize_t swappiness_para_write(struct file *file,
		const char __user *buff, size_t len, loff_t *ppos)
{
	char kbuf[PARA_BUF_LEN] = {'\0'};
	char *str;
	long val;

	if (len > PARA_BUF_LEN - 1) {
		pr_err("len %zu is too long\n", len);
		return -EINVAL;
	}

	if (copy_from_user(&kbuf, buff, len))
		return -EFAULT;
	kbuf[len] = '\0';

	str = strstrip(kbuf);
	if (!str) {
		pr_err("buff %s is invalid\n", kbuf);
		return -EINVAL;
	}

	if (!debug_get_val(str, "vm_swappiness=", &val)) {
		g_swappiness = val;
		return len;
	}

	if (!debug_get_val(str, "direct_swappiness=", &val)) {
		g_direct_swappiness = val;
		return len;
	}

	if (!debug_get_val(str, "swapd_swappiness=", &val)) {
		g_hybridswapd_swappiness = val;
		return len;
	}

	return -EINVAL;
}

static ssize_t swappiness_para_read(struct file *file,
		char __user *buffer, size_t count, loff_t *off)
{
	char kbuf[PARA_BUF_LEN] = {'\0'};
	int len;

	len = snprintf(kbuf, PARA_BUF_LEN, "vm_swappiness: %d\n", g_swappiness);
	len += snprintf(kbuf + len, PARA_BUF_LEN - len,
			"direct_swappiness: %d\n", g_direct_swappiness);
	len += snprintf(kbuf + len, PARA_BUF_LEN - len,
			"swapd_swappiness: %d\n", g_hybridswapd_swappiness);

	if (len == PARA_BUF_LEN)
		kbuf[len - 1] = '\0';

	if (len > *off)
		len -= *off;
	else
		return 0;

	if (copy_to_user(buffer, kbuf + *off, (len < count ? len : count)))
		return -EFAULT;

	*off += (len < count ? len : count);
	return (len < count ? len : count);
}

static const struct proc_ops proc_swappiness_para_ops = {
	.proc_write	= swappiness_para_write,
	.proc_read	= swappiness_para_read,
};

static int __init create_swappiness_para_proc(void)
{
	para_entry = proc_create("swappiness_para", 0664, oplus_mem_proc_dir,
				 &proc_swappiness_para_ops);
	if (para_entry) {
		/* the system user of Android */
		proc_set_user(para_entry, GLOBAL_ROOT_UID, KGIDT_INIT(1000));
		pr_info("Register swappiness_para interface passed.\n");
		return 0;
	}

	pr_err("Register swappiness_para interface failed.\n");
	return -ENOMEM;
}

static void destroy_swappiness_para_proc(void)
{
	proc_remove(para_entry);
	para_entry = NULL;
}

static int __init zram_opt_init(void)
{
	int ret = 0;
	struct task_struct *p = NULL;
	struct task_struct *p1 = NULL;

	ret = create_swappiness_para_proc();
	if (ret)
		return ret;

	ret = register_zram_opt_vendor_hooks();
	if (ret != 0) {
		destroy_swappiness_para_proc();
		return ret;
	}

	rcu_read_lock();
	for_each_process(p) {
		if (p->flags & PF_KTHREAD) {
			if (!strncmp(p->comm, KSWAPD_COMM,
				     sizeof(KSWAPD_COMM) - 1)) {
				g_kswapd_pid = p->pid;
				break;
			}
		}
	}
	rcu_read_unlock();

	rcu_read_lock();
	for_each_process(p1) {
		if (p1->flags & PF_KTHREAD) {
			if (!strncmp(p1->comm, KCOMPACTD_COMM,
				     sizeof(KCOMPACTD_COMM) - 1)) {
				g_kcompactd_pid = p1->pid;
				break;
			}
		}
	}
	rcu_read_unlock();

	pr_info("zram_opt_init succeed kswapd %d,kcompactd %d !\n", g_kswapd_pid, g_kcompactd_pid);
	return 0;
}

static void __exit zram_opt_exit(void)
{
	unregister_zram_opt_vendor_hooks();
	destroy_swappiness_para_proc();

	pr_info("zram_opt_exit succeed!\n");

	return;
}

module_init(zram_opt_init);
module_exit(zram_opt_exit);

static int swappiness_param_set(const char *val, const struct kernel_param *kp)
{
	unsigned int swappiness;
	int ret;

	ret = kstrtouint(val, 0, &swappiness);
	if (ret)
		return ret;
	if (swappiness > 200)
		return -EINVAL;

	return param_set_int(val, kp);
}

static const struct kernel_param_ops swappiness_param_ops = {
	.set = swappiness_param_set,
	.get = param_get_int,
};

module_param_cb(vm_swappiness, &swappiness_param_ops, &g_swappiness, 0644);
module_param_cb(direct_vm_swappiness, &swappiness_param_ops,
		&g_direct_swappiness, 0644);
module_param_named(kswapd_pid, g_kswapd_pid, int, S_IRUGO | S_IWUSR);
module_param_named(kcompactd_pid, g_kcompactd_pid, int, S_IRUGO | S_IWUSR);
module_param_cb(hybridswapd_swappiness, &swappiness_param_ops,
		&g_hybridswapd_swappiness, 0644);
MODULE_LICENSE("GPL v2");
