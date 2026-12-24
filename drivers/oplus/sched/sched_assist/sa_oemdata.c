// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2022 Oplus. All rights reserved.
 */
#include <linux/slab.h>
#include <linux/sched/task.h>
#include <linux/minmax.h>
#include <asm/cache.h>
#include <linux/topology.h>
#include <linux/vmalloc.h>
#include <asm/barrier.h>
#include <uapi/linux/sched/types.h>
#include "../../../../kernel/sched/sched.h"
#include "sa_oemdata.h"
#include "sched_assist.h"
#include "sa_common.h"


struct kmem_cache *oplus_task_struct_cachep;
EXPORT_SYMBOL(oplus_task_struct_cachep);

static void init_oplus_task_struct(struct oplus_task_struct *ots)
{
	memset(ots, 0, sizeof(struct oplus_task_struct));

	RB_CLEAR_NODE(&ots->ux_entry);
	RB_CLEAR_NODE(&ots->exec_time_node);
	atomic64_set(&ots->inherit_ux, 0);
	ots->ux_priority = -1;
	ots->ux_nice = -1;
	cpumask_clear(&ots->cpus_requested);
	ots->target_process = -1;
	INIT_LIST_HEAD(&ots->fbg_list);
#ifdef CONFIG_LOCKING_PROTECT
	INIT_LIST_HEAD(&ots->locking_entry);
	ots->locking_start_time = 0;
	ots->locking_depth = 0;
#endif
	ots->preferred_cluster_id = -1;
	ots->fbg_depth = -1;
}

static struct oplus_task_struct *alloc_oplus_task_struct(struct task_struct *tsk)
{
	struct oplus_task_struct *ots;

	ots = kmem_cache_alloc(oplus_task_struct_cachep, GFP_ATOMIC);
	if (ots) {
		init_oplus_task_struct(ots);
		ots->task = tsk;
	}

	return ots;
}

static inline void free_oplus_task_struct(struct oplus_task_struct *ots)
{
	if (!ots)
		return;

	kmem_cache_free(oplus_task_struct_cachep, ots);
}

void android_vh_dup_task_struct_handler(void *unused,
		struct task_struct *tsk, struct task_struct *orig)
{
	struct oplus_task_struct *ots;
	struct oplus_task_struct *orig_ots;

	if (!tsk || !orig)
		return;

	/* The required space has been allocated */
	if (!IS_ERR_OR_NULL((void *)tsk->android_oem_data1[OTS_IDX]))
		return;

	ots = alloc_oplus_task_struct(tsk);
	if (!ots)
		return;

	/* if thread fork from RenderThread, inherit its IM_FLAG_RENDER_THREAD */
	orig_ots = get_oplus_task_struct(orig);
	if (!IS_ERR_OR_NULL(orig_ots)) {
		if (test_bit(IM_FLAG_RENDER_THREAD, &orig_ots->im_flag) && !strcmp(orig->comm, "RenderThread")) {
			set_bit(IM_FLAG_RENDER_THREAD, &ots->im_flag);
		}
	}

	smp_mb();

	WRITE_ONCE(tsk->android_oem_data1[OTS_IDX], (u64) ots);
}

void android_vh_free_task_handler(void *unused, struct task_struct *tsk)
{
	struct oplus_task_struct *ots = NULL;

	if (!tsk)
		return;

	ots = (struct oplus_task_struct *) READ_ONCE(tsk->android_oem_data1[OTS_IDX]);
	if (IS_ERR_OR_NULL(ots))
		return;


	WRITE_ONCE(tsk->android_oem_data1[OTS_IDX], 0);
	barrier();

#ifdef CONFIG_LOCKING_PROTECT
	list_del_init(&ots->locking_entry);
#endif
	RB_CLEAR_NODE(&ots->ux_entry);
	RB_CLEAR_NODE(&ots->exec_time_node);
	list_del_init(&ots->fbg_list);
	ots->task = NULL;
	smp_mb();

	free_oplus_task_struct(ots);
}

static void attach_oplus_task_struct(struct task_struct *p)
{
	struct oplus_task_struct *ots;

	if (get_oplus_task_struct(p))
		return;

	ots = alloc_oplus_task_struct(p);
	if (!ots)
		return;

	smp_mb();
	WRITE_ONCE(p->android_oem_data1[OTS_IDX], (u64) ots);
}

static void alloc_ots_mem_for_all_threads(void)
{
	struct task_struct *p, *g;
	int cpu;

	read_lock(&tasklist_lock);
	for_each_process_thread(g, p)
		attach_oplus_task_struct(p);

	for_each_possible_cpu(cpu)
		attach_oplus_task_struct(cpu_rq(cpu)->idle);
	read_unlock(&tasklist_lock);
}

int sa_oemdata_init(void)
{
	oplus_task_struct_cachep = kmem_cache_create("oplus_task_struct",
			sizeof(struct oplus_task_struct), 0, SLAB_ACCOUNT, NULL);

	return oplus_task_struct_cachep ? 0 : -ENOMEM;
}

/* Only before sa_oemdata_attach() */
void sa_oemdata_exit(void)
{
	kmem_cache_destroy(oplus_task_struct_cachep);
}

/* Attach the data to all of the tasks */
void sa_oemdata_attach(void)
{
	if (REGISTER_TRACE_VH(android_vh_free_task, android_vh_free_task_handler))
		return;

	REGISTER_TRACE_VH(android_vh_dup_task_struct, android_vh_dup_task_struct_handler);

	alloc_ots_mem_for_all_threads();
}
