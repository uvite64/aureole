/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (C) 2020 Oplus. All rights reserved.
 */


#ifndef _OPLUS_SA_FAIR_H_
#define _OPLUS_SA_FAIR_H_

extern struct ux_sched_cputopo ux_sched_cputopo;

void task_tpd_mask(struct task_struct *tsk, cpumask_t *request);
bool task_tpd_check(struct task_struct *tsk, int dst_cpu);

bool should_ux_task_skip_cpu(struct task_struct *task, unsigned int dst_cpu);
bool should_ux_task_skip_eas(struct task_struct *p);
bool set_ux_task_to_prefer_cpu(struct task_struct *task, int *orig_target_cpu);
void oplus_replace_next_task_fair(struct rq *rq, struct task_struct **p, struct sched_entity **se, bool *repick, bool simple);
void oplus_check_preempt_wakeup(struct rq *rq, struct task_struct *p, bool *preempt, bool *nopreempt);

int oplus_idle_cpu(int cpu);

extern struct ux_sched_cputopo ux_sched_cputopo;



/* register vender hook in kernel/sched/fair.c */
void android_rvh_place_entity_handler(void *unused, struct cfs_rq *cfs_rq, struct sched_entity *se, int initial, u64 vruntime);
void android_rvh_check_preempt_tick_handler(void *unused, struct task_struct *task,
			unsigned long *ideal_runtime, bool *skip_preempt,
			unsigned long delta_exec, struct cfs_rq *cfs_rq,
			struct sched_entity *se, unsigned int granularity);
void android_rvh_check_preempt_wakeup_handler(void *unused, struct rq *rq, struct task_struct *p, bool *preempt, bool *nopreempt,
	int wake_flags, struct sched_entity *se, struct sched_entity *pse, int next_buddy_marked, unsigned int granularity);
void android_rvh_post_init_entity_util_avg_handler(void *unused, struct sched_entity *se);
void android_rvh_replace_next_task_fair_handler(void *unused, struct rq *rq, struct task_struct **p, struct sched_entity **se,
	bool *repick, bool simple, struct task_struct *prev);
void android_rvh_can_migrate_task_handler(void *unused, struct task_struct *p, int dst_cpu, int *can_migrate);
void android_rvh_enqueue_entity_handler(void *unused, struct cfs_rq *cfs, struct sched_entity *se);
void android_rvh_dequeue_entity_handler(void *unused, struct cfs_rq *cfs, struct sched_entity *se);

#endif /* _OPLUS_SA_FAIR_H_ */
