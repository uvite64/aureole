/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (C) 2020 Oplus. All rights reserved.
 */


#ifndef _OPLUS_SCHED_ASSIST_H_
#define _OPLUS_SCHED_ASSIST_H_

#include <trace/hooks/sched.h>
#include <trace/hooks/topology.h>
#include <trace/events/task.h>

#define REGISTER_TRACE_VH(vender_hook, handler)				\
({									\
	int __ret = register_trace_##vender_hook(handler, NULL);	\
									\
	if (__ret)							\
		ux_err("failed to register_trace_"#vender_hook", ret=%d\n", __ret); \
	__ret;								\
})

/* Restricted hooks can not be unregistered */
#define REGISTER_TRACE_RVH		REGISTER_TRACE_VH

#endif /* _OPLUS_SCHED_ASSIST_H_ */
