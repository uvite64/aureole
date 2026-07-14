// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2020 Oplus. All rights reserved.
 */


#include "sched_assist.h"
#include "sa_common.h"
#include "sa_fair.h"
#include "sa_priority.h"
#include "../../../../kernel/sched/sched.h"
#include <linux/list.h>
#include <linux/sched.h>
#if IS_ENABLED(CONFIG_OPLUS_FEATURE_FRAME_BOOST)
#include "../frame_boost/frame_group.h"
#endif



#include "trace_sched_assist.h"
#ifdef CONFIG_LOCKING_PROTECT
#include "sched_assist_locking.h"
#endif

extern unsigned int sysctl_sched_latency;

#define MS_TO_NS (1000000)


static inline struct task_struct *task_of(struct sched_entity *se)
{
	return container_of(se, struct task_struct, se);
}

int oplus_idle_cpu(int cpu)
{
	struct rq *rq = cpu_rq(cpu);

	if (rq->curr != rq->idle)
		return 0;

	if (rq->nr_running)
		return 0;

#if IS_ENABLED(CONFIG_SMP)
	if (rq->ttwu_pending)
		return 0;
#endif

	return 1;
}

static inline int get_task_cls_for_scene(struct task_struct *task)
{
	struct ux_sched_cputopo ux_cputopo = ux_sched_cputopo;
	int cls_max = ux_cputopo.cls_nr - 1;
	int cls_mid = cls_max - 1;
	unsigned long im_flag;

	/* only one cluster or init failed */
	if (unlikely(cls_max <= 0))
		return 0;

	/* for 2 clusters cpu, mid = max */
	if (cls_mid == 0)
		cls_mid = cls_max;

	/*
	 * for launch scene, heavy ux task avoid move to min capacity cluster,
	 * but light thread should scan from min capacity cluster.
	 */
	im_flag = oplus_get_im_flag(task);
	if (sched_assist_scene(SA_LAUNCH)) {
		if (test_bit(IM_FLAG_LIGHT_THREAD, &im_flag)) {
			return 0;
		} else if (test_sched_assist_ux_type(task, SA_TYPE_HEAVY | SA_TYPE_ANIMATOR)) {
			return test_sched_assist_ux_type(task, SA_TYPE_ANIMATOR) ? cls_mid : cls_max;
		}
	}

	if (global_lowend_plat_opt && test_sched_assist_ux_type(task, SA_TYPE_HEAVY) && is_heavy_load_top_task(task))
		return cls_mid;

	if (sched_assist_scene(SA_ANIM) && test_sched_assist_ux_type(task, SA_TYPE_ANIMATOR))
		return is_task_util_over(task, BOOST_THRESHOLD_UNIT) ? cls_mid : 0;

	if (sched_assist_scene(SA_LAUNCHER_SI))
		return is_task_util_over(task, BOOST_THRESHOLD_UNIT) ? cls_mid : 0;

	if (test_bit(IM_FLAG_CAMERA_HAL, &im_flag))
		return cls_mid;

	return 0;
}

static inline bool is_ux_task_prefer_cpu_for_scene(struct task_struct *task, unsigned int cpu)
{
	struct ux_sched_cputopo ux_cputopo = ux_sched_cputopo;
	int cls_id = ux_cputopo.cls_nr - 1;

	/* only one cluster or init failed */
	if (unlikely(cls_id <= 0))
		return true;

	cls_id = get_task_cls_for_scene(task);
	return arch_scale_cpu_capacity(cpu) >= ux_cputopo.sched_cls[cls_id].capacity;
}

static inline bool skip_rt_and_ux(struct task_struct *p)
{
	return !(sched_assist_scene(SA_LAUNCH) && p->pid == p->tgid
		&& !test_sched_assist_ux_type(p, SA_TYPE_URGENT_MASK));
}

bool should_ux_task_skip_cpu(struct task_struct *task, unsigned int dst_cpu)
{
	struct oplus_rq *orq = NULL;
	int reason = -1;
	unsigned long im_flag;

	if (unlikely(!global_sched_assist_enabled))
		return false;

	if (!test_task_ux(task))
		return false;


	if (!is_ux_task_prefer_cpu_for_scene(task, dst_cpu)) {
		reason = 0;
		goto skip;
	}

	if (skip_rt_and_ux(task)) {
		if (cpu_rq(dst_cpu)->rt.rt_nr_running) {
			reason = 1;
			goto skip;
		}

		/* camera hal thread only skip rt, because they are too much,
		 * if they skip each other, maybe easily jump to super big core. :(
		 */
		im_flag = oplus_get_im_flag(task);
		if (test_bit(IM_FLAG_CAMERA_HAL, &im_flag))
			return false;

		orq = (struct oplus_rq *) cpu_rq(dst_cpu)->android_oem_data1;
		if (orq_has_ux_tasks(orq)) {
			reason = 2;
			goto skip;
		}
	}

	return false;

skip:
	if (unlikely(global_debug_enabled & DEBUG_FTRACE))
		trace_printk("ux task=%-12s pid=%d skip_cpu=%d reason=%d\n", task->comm, task->pid, dst_cpu, reason);

	return true;
}
EXPORT_SYMBOL(should_ux_task_skip_cpu);

static inline bool is_launcher(struct task_struct *task)
{
	unsigned long im_flag;

	im_flag = oplus_get_im_flag(task);
	return  test_bit(IM_FLAG_LAUNCHER, &im_flag);
}
static inline bool strict_ux_task(struct task_struct *task)
{
	return sched_assist_scene(SA_LAUNCH) && (task->pid == task->tgid)
		&& (task->tgid == save_top_app_tgid) && !is_launcher(task);
}

/*
 * The margin used when comparing utilization with CPU capacity.
 *
 * (default: ~20%)
 */
#define fits_capacity(cap, max)	((cap) * 1280 < (max) * 1024)

#ifdef CONFIG_UCLAMP_TASK
static inline unsigned long uclamp_task_util(struct task_struct *p)
{
	return clamp(oplus_task_util(p),
		     uclamp_eff_value(p, UCLAMP_MIN),
		     uclamp_eff_value(p, UCLAMP_MAX));
}
#else
static inline unsigned long uclamp_task_util(struct task_struct *p)
{
	return oplus_task_util(p);
}
#endif

static inline bool task_fits_capacity(struct task_struct *p, long capacity)
{
	return fits_capacity(uclamp_task_util(p), capacity);
}

static inline bool task_fits_max(struct task_struct *p, int dst_cpu)
{
	unsigned long capacity = 0;

	struct rq *rq = cpu_rq(dst_cpu);

	capacity = rq->cpu_capacity;

	return task_fits_capacity(p, capacity);
}


/* Todo:  @bug:7901603 This function needs to be put into is_ux_task_prefer_cpu_for_scene */
static inline bool ux_eas_skip_little_cluster(struct task_struct *p, int dst_cpu)
{
	int cls_id = topology_physical_package_id(dst_cpu);
	int prefer_cls_id = get_task_cls_for_scene(p);

	if (cls_id == 0 && prefer_cls_id == 0)
		return task_fits_max(p, dst_cpu);

	return true;
}

static inline bool select_target_cpu_fastpath(struct task_struct *task, int target_cpu)
{
	struct rq *orig_rq = cpu_rq(target_cpu);
	struct oplus_rq *orig_orq = (struct oplus_rq *)orig_rq->android_oem_data1;

	if (test_task_ux(orig_rq->curr))
		return false;

	if (orq_has_ux_tasks(orig_orq))
		return false;

	if (orig_rq->rt.rt_nr_running)
		return false;

	if (!ux_eas_skip_little_cluster(task, target_cpu))
		return false;

	if (!is_ux_task_prefer_cpu_for_scene(task, target_cpu))
		return false;

	return true;
}


bool set_ux_task_to_prefer_cpu(struct task_struct *task, int *orig_target_cpu)
{
	struct rq *rq = NULL;
	struct oplus_rq *orq = NULL;
	struct ux_sched_cputopo ux_cputopo = ux_sched_cputopo;
	int cls_nr = ux_cputopo.cls_nr - 1;
	int start_cls = -1;
	int cpu = 0;
	int direction = -1;
	int subopt_cpu = -1;
	int orig_cls_id = 0;

	if (unlikely(!global_sched_assist_enabled))
		return false;

	if (unlikely(cls_nr <= 0))
		return false;

	if (!test_task_ux(task))
		return false;

	/* 1. fastpath */
	if (*orig_target_cpu >= 0 && *orig_target_cpu < OPLUS_NR_CPUS) {
		orig_cls_id = topology_physical_package_id(*orig_target_cpu);
		if (select_target_cpu_fastpath(task, *orig_target_cpu))
			return false;
	}

	start_cls = cls_nr = get_task_cls_for_scene(task);
	if (start_cls < orig_cls_id) {
		start_cls = cls_nr = orig_cls_id;
	}

	if (cls_nr != ux_cputopo.cls_nr - 1)
		direction = 1;
retry:
	for_each_cpu(cpu, &ux_cputopo.sched_cls[cls_nr].cpus) {
		rq = cpu_rq(cpu);
		orq = (struct oplus_rq *) rq->android_oem_data1;

		/* fit status to check if taks util fits cpu capacity */
		if (cls_nr == 0 && !task_fits_max(task, cpu))
			break;

		/*
		 * strict_ux case: The system runs on a heavy load picking no cpu,
		 *  and prevent EAS picking a small core
		 */
		if (strict_ux_task(task) && (subopt_cpu == -1)&& cpu_online(cpu) && cpu_active(cpu) && cpumask_test_cpu(cpu, task->cpus_ptr))
			subopt_cpu = cpu;

		/* If an ux thread running on this CPU, drop it! */
		if (oplus_get_ux_state(rq->curr) & SCHED_ASSIST_UX_MASK)
			continue;

		if (orq_has_ux_tasks(orq))
			continue;

		if (rq->curr->prio < MAX_RT_PRIO)
			continue;

		/* If there are rt threads in runnable state on this CPU, drop it! */
		if (rt_rq_is_runnable(&rq->rt))
			continue;

		if (cpu_online(cpu) && cpu_active(cpu) && cpumask_test_cpu(cpu, task->cpus_ptr)) {
			*orig_target_cpu = cpu;
			trace_set_ux_task_to_prefer_cpu(task, "normal", *orig_target_cpu, subopt_cpu, cls_nr, start_cls);
			return true;
		}
	}


	cls_nr = cls_nr + direction;
	if (cls_nr > 0 && cls_nr < ux_cputopo.cls_nr)
		goto retry;

	if (subopt_cpu != -1) {
		*orig_target_cpu = subopt_cpu;
		trace_set_ux_task_to_prefer_cpu(task, "subopt", *orig_target_cpu, subopt_cpu, cls_nr, start_cls);
		return true;
	}
	return false;
}
EXPORT_SYMBOL(set_ux_task_to_prefer_cpu);

bool should_ux_task_skip_eas(struct task_struct *p)
{
	return test_task_ux(p) && global_sched_assist_scene && !sched_assist_scene(SA_CAMERA);
}
EXPORT_SYMBOL(should_ux_task_skip_eas);

/* The ux state of the threads of the camera HAL can be ignored */
static inline bool camera_ux_disabled(struct oplus_task_struct *ots)
{
	return global_sched_disable_camera_ux && !IS_ERR_OR_NULL(ots) &&
		test_bit(IM_FLAG_CAMERAHAL_THREAD, &ots->im_flag);
}

void oplus_replace_next_task_fair(struct rq *rq, struct task_struct **p, struct sched_entity **se, bool *repick, bool simple)
{
	struct oplus_rq *orq = (struct oplus_rq *) rq->android_oem_data1;
	struct rb_node *node;
	unsigned long irqflag;

	if (unlikely(!global_sched_assist_enabled))
		return;

	spin_lock_irqsave(orq->ux_list_lock, irqflag);
	smp_mb__after_spinlock();
	if (!orq_has_ux_tasks(orq)) {
		spin_unlock_irqrestore(orq->ux_list_lock, irqflag);
		return;
	}

	while ((node = rb_first_cached(&orq->ux_list)) != NULL) {
		struct oplus_task_struct *ots = rb_entry(node, struct oplus_task_struct, ux_entry);
		struct task_struct *temp = ots_to_ts(ots);

		if (unlikely(!temp)) {
			update_ux_timeline_task_removal(orq, ots);
			continue;
		}

		if (unlikely(task_cpu(temp) != rq->cpu)) {
			update_ux_timeline_task_removal(orq, ots);
			put_task_struct(temp);
			DEBUG_BUG_ON(1);
			continue;
		}

		if (unlikely(!test_task_ux(temp))) {
			update_ux_timeline_task_removal(orq, ots);
			put_task_struct(temp);

			/*
			 * WARNING:
			 * Too many print logs may cause the following problems
			 * so WARN_ON here is not smart:
			 * a) this may affect standby power consumption;
			 * b) Too many logs may cause the device to crash because
			 *	  it currently holds rq->lock;
			 */
			/* WARN_ON(1); */
			continue;
		}

		if (camera_ux_disabled(ots)) {
			update_ux_timeline_task_removal(orq, ots);
			put_task_struct(temp);
			continue;
		}

		*p = temp;
		*se = &temp->se;
		*repick = true;

		break;
	}
	spin_unlock_irqrestore(orq->ux_list_lock, irqflag);
}
EXPORT_SYMBOL(oplus_replace_next_task_fair);

inline void oplus_check_preempt_wakeup(struct rq *rq, struct task_struct *p, bool *preempt, bool *nopreempt)
{
	struct task_struct *curr;
	struct oplus_rq *orq;
	struct oplus_task_struct *ots;
	unsigned long irqflag;
	bool wake_ux;
	bool curr_ux;

	/* this cpu is running in this function, no rcu primitives needed*/
	curr = rq->curr;
	ots = get_oplus_task_struct(curr);
#ifdef CONFIG_LOCKING_PROTECT
	if (!IS_ERR_OR_NULL(ots)) {
		if (task_inlock(ots) && !task_skip_protect(p)) {

			*nopreempt = true;
			*preempt = false;
			return;
		}
	}
#endif

	if (likely(!global_sched_assist_enabled))
		return;

	wake_ux = test_task_ux(p) && !camera_ux_disabled(get_oplus_task_struct(p));
	curr_ux = test_task_ux(curr) && !camera_ux_disabled(ots);

	if (!wake_ux && !curr_ux)
		return;

	/* ux can preempt un-ux */
	if (wake_ux && !curr_ux) {
		*preempt = true;
		return;
	}

	if (!wake_ux && curr_ux) {
		*nopreempt = true;
		return;
	}


	/* both of wake_task and curr_task are ux */
	orq = (struct oplus_rq *) rq->android_oem_data1;
	spin_lock_irqsave(orq->ux_list_lock, irqflag);
	smp_mb__after_spinlock();
	if (!IS_ERR_OR_NULL(ots) && !oplus_rbnode_empty(&ots->ux_entry)) {
		/* account_ux_runtime(rq, curr); */
		if (need_wakeup_preempt(orq, ots)) {
			*preempt = true;
		} else {
			*nopreempt = true;
		}
	}
	spin_unlock_irqrestore(orq->ux_list_lock, irqflag);
}
EXPORT_SYMBOL(oplus_check_preempt_wakeup);


/* implement vender hook in driver/android/fair.c */void android_rvh_check_preempt_tick_handler(void *unused, struct task_struct *task,
			unsigned long *ideal_runtime, bool *skip_preempt,
			unsigned long delta_exec, struct cfs_rq *cfs_rq,
			struct sched_entity *se, unsigned int granularity)
{
	struct rq *rq;
	struct oplus_rq *orq;
	struct oplus_task_struct *ots;
	unsigned long irqflag;

#ifdef CONFIG_LOCKING_PROTECT
	check_preempt_tick_handler_locking(task, ideal_runtime, skip_preempt, delta_exec,
		cfs_rq,	se, granularity);
#endif

	if (likely(!global_sched_assist_enabled))
		return;

	/* check_preempt_tick hook is called within a loop, only handle when se is task's.
	 * when entity_is_task is true, task_of(se), parameter task and current are the same.
	 */
	if (!entity_is_task(se)) {
		return;
	}
	ots = get_oplus_task_struct(task);
	if (IS_ERR_OR_NULL(ots)) {
		return;
	}

	rq = task_rq(task);
	orq = (struct oplus_rq *) rq->android_oem_data1;

	if (camera_ux_disabled(ots))
		return;

	if (oplus_rbnode_empty(&ots->ux_entry) && (!oplus_rbtree_empty(&orq->ux_list))) {
		resched_curr(rq);
		return;
	}

	spin_lock_irqsave(orq->ux_list_lock, irqflag);
	smp_mb__after_spinlock();
	if (!oplus_rbnode_empty(&ots->ux_entry)) {
		if (need_resched_ux(orq, ots, delta_exec)) {
			resched_curr(rq);
		} else {
			*skip_preempt = true;
		}
	}
	spin_unlock_irqrestore(orq->ux_list_lock, irqflag);
}

void android_rvh_enqueue_entity_handler(void *unused, struct cfs_rq *cfs, struct sched_entity *se)
{
#ifdef CONFIG_LOCKING_PROTECT
	struct task_struct *p = entity_is_task(se) ? task_of(se) : NULL;
	struct rq *rq = rq_of(cfs);

	enqueue_locking_thread(rq, p);
#endif
}

void android_rvh_dequeue_entity_handler(void *unused, struct cfs_rq *cfs, struct sched_entity *se)
{
#ifdef CONFIG_LOCKING_PROTECT
	struct task_struct *p = entity_is_task(se) ? task_of(se) : NULL;
	struct rq *rq = rq_of(cfs);

	dequeue_locking_thread(rq, p);
#endif
}

void android_rvh_check_preempt_wakeup_handler(void *unused, struct rq *rq, struct task_struct *p, bool *preempt, bool *nopreempt,
	int wake_flags, struct sched_entity *se, struct sched_entity *pse, int next_buddy_marked, unsigned int granularity)
{
	oplus_check_preempt_wakeup(rq, p, preempt, nopreempt);
}

/*add hook for new task util init*/
void android_rvh_post_init_entity_util_avg_handler(void *unused, struct sched_entity *se)
{
	struct task_struct *task = task_of(se);
	struct sched_avg *sa = &se->avg;

	/*in douyin scene,decease new task util for low power issue*/
	if ((!strcmp(task->group_leader->comm, "droid.ugc.aweme")) && (sa->util_avg >= 50))
		sa->util_avg = 50;
}

void android_rvh_replace_next_task_fair_handler(void *unused,
		struct rq *rq, struct task_struct **p, struct sched_entity **se, bool *repick, bool simple, struct task_struct *prev)
{
	oplus_replace_next_task_fair(rq, p, se, repick, simple);
#ifdef CONFIG_LOCKING_PROTECT
	if (*repick != true)
		oplus_replace_locking_task_fair(rq, p, se, repick);
#endif
}
EXPORT_SYMBOL(android_rvh_replace_next_task_fair_handler);

void android_rvh_can_migrate_task_handler(void *unused, struct task_struct *p, int dst_cpu, int *can_migrate)
{
	if (should_ux_task_skip_cpu(p, dst_cpu))
		*can_migrate = 0;

	/* have indicated that migration is rejected, no need more judgement */
	if (*can_migrate == 0)
		return;

#if IS_ENABLED(CONFIG_OPLUS_FEATURE_FRAME_BOOST)
	if (fbg_skip_migration(p, task_cpu(p), dst_cpu))
		*can_migrate = 0;
#endif
}

/*
 * Another module may have picked a CPU before, or given up with -1. Without
 * one, @new_cpu is INT_MAX and the kernel picks a CPU if it is not changed.
 */
void android_rvh_find_energy_efficient_cpu_handler(void *unused, struct task_struct *p,
		int prev_cpu, int sync, int *new_cpu)
{
	/* They look at the current tasks of other CPUs. */
	rcu_read_lock();
#if IS_ENABLED(CONFIG_OPLUS_FEATURE_FRAME_BOOST)
	set_frame_group_task_to_perfer_cpu(p, new_cpu);
#endif
	set_ux_task_to_prefer_cpu(p, new_cpu);
	rcu_read_unlock();
}
