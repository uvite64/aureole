# SPDX-License-Identifier: GPL-2.0-only

obj-$(CONFIG_HYBRIDSWAP_ZRAM) += oplus_bsp_hybridswap_zram.o

oplus_bsp_hybridswap_zram-y := zcomp.o zram_drv.o
oplus_bsp_hybridswap_zram-$(CONFIG_HYBRIDSWAP) += hybridswap/hybridmain.o \
						  hybridswap/hybridswapd.o \
						  hybridswap/hybridswap.o
