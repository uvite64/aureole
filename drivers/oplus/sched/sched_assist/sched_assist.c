// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2020 Oplus. All rights reserved.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/version.h>
#include "../../../../kernel/sched/sched.h"
#include <trace/hooks/cgroup.h>
#include <trace/hooks/signal.h>

#include "../late_start.h"
#include "sched_assist.h"
#include "sa_common.h"
#include "sa_sysfs.h"
#include "sa_exec.h"
#include "sa_fair.h"
#include "sa_oemdata.h"
#include "sa_priority.h"


#ifdef CONFIG_LOCKING_PROTECT
#include "sched_assist_locking.h"
#endif

#define HI_MASK		0xFF00000000000000UL
#define HI_FLAG		0xAB00000000000000UL

static void set_ux_to_task(struct task_struct *new) {
	struct pt_regs *childregs = task_pt_regs(new);
	unsigned long newsp;
	unsigned long fn_addr;
	void __user *user_sp_ptr;

	if (is_compat_thread(task_thread_info(new)))
		newsp = childregs->compat_sp;
	else
		newsp = childregs->sp;

	if ((void *)newsp == NULL)
		return;

	user_sp_ptr = (void __user *)(uintptr_t)(newsp);
	if (0 != copy_from_user(&fn_addr, user_sp_ptr, sizeof(unsigned long)))
		return;

	if ((fn_addr & HI_MASK) != HI_FLAG)
		return;

	oplus_set_ux_state_lock(new, oplus_get_ux_state(current->group_leader), true);
}

static void android_rvh_wake_up_new_task_handler(void *unused, struct task_struct *new) {
	set_ux_to_task(new);
}

/* Ported from walt.c BEGIN */
static void android_rvh_update_cpus_allowed_handler(void *unused, struct task_struct *p,
						cpumask_var_t cpus_requested,
						const struct cpumask *new_mask, int *ret)
{
	struct oplus_task_struct *ots = get_oplus_task_struct(p);
	if (IS_ERR_OR_NULL(ots))
		return;

	if (!cpumask_empty(&ots->cpus_requested) && cpumask_subset(&ots->cpus_requested, cpus_requested)) {
		*ret = set_cpus_allowed_ptr(p, &ots->cpus_requested);
	}
}

static void android_rvh_sched_setaffinity_handler(void *unused, struct task_struct *p,
					  const struct cpumask *in_mask,
					  int *retval)
{
	struct oplus_task_struct *ots;
	/* nothing to do if the affinity call failed */
	if (*retval)
		return;

	ots = get_oplus_task_struct(p);
	if (IS_ERR_OR_NULL(ots))
		return;
	/*
	 * cache the affinity for user space tasks so that they
	 * can be restored during cpuset cgroup change.
	 */
	if (!(p->flags & PF_KTHREAD))
		cpumask_and(&ots->cpus_requested, in_mask, cpu_possible_mask);
}

/* Ported from walt.c END */

/*
 * There is no way back once the first restricted hook is registered: it can
 * not be unregistered, so the module has to stay. Without one of the other
 * hooks only the feature behind it is missing.
 */
static int register_scheduler_vendor_hooks(void)
{
	int ret;

	/* A task has to be taken off the list of ux tasks when it is dequeued */
	ret = REGISTER_TRACE_RVH(android_rvh_dequeue_task, android_rvh_dequeue_task_handler);
	if (ret)
		return ret;

	sa_oemdata_attach();

	/* register vender hook in kernel/sched/fair.c */
	REGISTER_TRACE_RVH(android_rvh_check_preempt_tick, android_rvh_check_preempt_tick_handler);
	REGISTER_TRACE_RVH(android_rvh_can_migrate_task, android_rvh_can_migrate_task_handler);
	REGISTER_TRACE_RVH(android_rvh_find_energy_efficient_cpu, android_rvh_find_energy_efficient_cpu_handler);
	REGISTER_TRACE_RVH(android_rvh_post_init_entity_util_avg, android_rvh_post_init_entity_util_avg_handler);
	if (!REGISTER_TRACE_RVH(android_rvh_dequeue_entity, android_rvh_dequeue_entity_handler))
		REGISTER_TRACE_RVH(android_rvh_enqueue_entity, android_rvh_enqueue_entity_handler);

	REGISTER_TRACE_RVH(android_rvh_check_preempt_wakeup, android_rvh_check_preempt_wakeup_handler);
	REGISTER_TRACE_RVH(android_rvh_replace_next_task_fair, android_rvh_replace_next_task_fair_handler);

	/* register vender hook in kernel/sched/topology.c */
	REGISTER_TRACE_VH(android_vh_build_sched_domains, android_vh_build_sched_domains_handler);

	/* register vender hook in  kernel/sched/rt.c */
	REGISTER_TRACE_RVH(android_rvh_find_lowest_rq, android_rvh_find_lowest_rq_handler);

	/* register vender hook in kernel/sched/core.c */
	REGISTER_TRACE_RVH(android_rvh_enqueue_task, android_rvh_enqueue_task_handler);
	REGISTER_TRACE_RVH(android_rvh_sched_fork, android_rvh_sched_fork_handler);
	REGISTER_TRACE_RVH(android_rvh_schedule, android_rvh_schedule_handler);
	REGISTER_TRACE_RVH(android_vh_scheduler_tick, android_vh_scheduler_tick_handler);

	/* register vender hook in fs/exec.c */
	REGISTER_TRACE_VH(task_rename, task_rename_handler);

	/* register vendor hook in kernel/signal.c  */
	REGISTER_TRACE_VH(android_vh_do_send_sig_info, android_vh_do_send_sig_handler);

	REGISTER_TRACE_VH(sched_stat_runtime, android_vh_sched_stat_runtime_handler);
	REGISTER_TRACE_RVH(android_rvh_update_cpus_allowed, android_rvh_update_cpus_allowed_handler);
	REGISTER_TRACE_RVH(android_rvh_sched_setaffinity, android_rvh_sched_setaffinity_handler);
#ifdef CONFIG_LOCKING_PROTECT
	sched_assist_locking_init();
#endif

	/* register vendor hook in kernel/core.c */
	REGISTER_TRACE_VH(android_vh_sched_setaffinity_early, android_vh_sched_setaffinity_early_handler);

	REGISTER_TRACE_VH(android_rvh_wake_up_new_task, android_rvh_wake_up_new_task_handler);


	return 0;
}

#define OPLUS_OEM_DATA_SIZE_TEST(ostruct, kstruct)		\
	BUILD_BUG_ON(sizeof(ostruct) > (sizeof(u64) *		\
		ARRAY_SIZE(((kstruct *)0)->android_oem_data1)))

static int __late_start oplus_sched_assist_init(void)
{
	int ret;

	/* compile time checks for vendor data size */
	OPLUS_OEM_DATA_SIZE_TEST(struct oplus_rq, struct rq);

	ret = sa_oemdata_init();
	if (ret != 0)
		return ret;

	global_sched_assist_enabled |= FEATURE_COMMON;

	ret = sched_assist_init_oplus_rq();
	if (ret)
		goto err_oemdata;

	update_ux_sched_cputopo();

	ret = register_scheduler_vendor_hooks();
	if (ret)
		goto err_rq;

	/* From here on, the module can not be unloaded. */
	oplus_sched_assist_proc_init();
	register_profile_event();
	ux_debug("sched assist init succeed!\n");
	return 0;

err_rq:
	sched_assist_exit_oplus_rq();
err_oemdata:
	sa_oemdata_exit();
	return ret;
}

oplus_sched_init(oplus_sched_assist_init);

MODULE_DESCRIPTION("Oplus Sched Assist Vender Hooks Driver");
MODULE_LICENSE("GPL v2");
