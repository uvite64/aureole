# SPDX-License-Identifier: GPL-2.0-only

# for the trace events
CFLAGS_sa_common.o := -I$(srctree)/$(src)

obj-$(CONFIG_OPLUS_FEATURE_SCHED_ASSIST)	+= oplus_bsp_sched_assist.o

oplus_bsp_sched_assist-y := sched_assist.o sa_common.o sa_sysfs.o sa_exec.o \
			    sa_fair.o sa_oemdata.o sa_priority.o
oplus_bsp_sched_assist-$(CONFIG_LOCKING_PROTECT)	+= sched_assist_locking.o
oplus_bsp_sched_assist-$(CONFIG_OPLUS_CPU_AUDIO_PERF) += sa_audio.o
