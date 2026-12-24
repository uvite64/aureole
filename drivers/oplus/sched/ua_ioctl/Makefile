# SPDX-License-Identifier: GPL-2.0-only

obj-$(CONFIG_UA_KERNEL_CPU_IOCTL) += ua_cpu_ioctl.o

ua_cpu_ioctl-y := ua_ioctl_common.o touch_ioctl.o
ifneq ($(CONFIG_OPLUS_FEATURE_FRAME_BOOST),)
ua_cpu_ioctl-y += frame_ioctl.o
endif
