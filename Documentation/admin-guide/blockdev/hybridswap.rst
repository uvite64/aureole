.. SPDX-License-Identifier: GPL-2.0

==========
HybridSwap
==========

HybridSwap is an extension of zram which was written by OPLUS. The driver is
in drivers/oplus/hybridswap_zram and replaces the in-tree zram driver, so
``CONFIG_ZRAM`` has to be off. Without ``CONFIG_HYBRIDSWAP`` it is a plain zram,
see Documentation/admin-guide/blockdev/zram.rst.

If the driver is built into the kernel, loading ``zram.ko`` and ``zsmalloc.ko``
from the vendor partitions does nothing and returns success. Recovery needs
that, since it does not boot if one of its modules can't be loaded. The same
goes for ``memfusion.ko`` of Transsion, which only works with the zram of the
vendor.

It moves anonymous memory in two steps:

1. The ``hybridswapd`` thread compresses pages into zram before the memory gets
   low. How much it takes from each memory cgroup depends on the app score
   which userspace sets.
2. The coldest compressed pages are written to a backing device, the "eswap",
   in extents of 32K. They are read back when an app faults on them, or all at
   once if userspace asks for it.

Setup
=====

HybridSwap needs a memory cgroup (v1) for each app and a block device for the
eswap, for example a loop device. The size of the device has to be a multiple of
32K. The disksize has to be set first::

	echo zstdn > /sys/block/zram0/comp_algorithm
	echo 4G > /sys/block/zram0/disksize
	echo /dev/block/loop20 > /sys/block/zram0/hybridswap_loop_device
	echo 1 > /sys/block/zram0/hybridswap_enable
	mkswap /dev/block/zram0
	swapon /dev/block/zram0

hybridswapd stays idle until it knows when to run. This starts it below 300 MB
of available memory, and lets it reclaim until 600 MB are available. If there
are still less than 400 MB after that, and less than 200 MB of free swap, it
sends the critical pressure event::

	echo "400 300 600 200" > /dev/memcg/memory.avail_buffers

Files in /sys/block/zram0
=========================

=========================  ====================================================
hybridswap_enable          1 starts hybridswapd and the eswap, 0 stops them.
                           Pages which are in the eswap can still be read.
hybridswap_core_enable     The same for the eswap only
hybridswap_swapd_pause     1 pauses hybridswapd
hybridswap_loop_device     Path of the backing device
backing_dev                Same as hybridswap_loop_device
hybridswap_quota_day       Bytes which may be written to the eswap per day
hybridswap_dev_life        1 reduces the quota to a tenth, for worn out flash.
                           Reads as "enable" or "disable".
hybridswap_zram_increase   Part of the disksize, in MB, which is backed by the
                           eswap. It isn't used to calculate how full zram is.
hybridswap_loglevel        0 (errors) to 3 (debug), the default is 2
hybridswap_meminfo         Size and usage of zram and eswap
hybridswap_stat_snap       Statistics of the eswap
hybridswap_vmstat          Statistics of hybridswapd
hybridswap_report          Recent errors
=========================  ====================================================

Files in a memory cgroup
========================

All of these are named ``memory.<name>``.

=========================  ====================================================
name                       Name of the app, for the statistics
app_uid                    Uid of the app, for the statistics
app_score                  0 to 1000. A high score is an app which is not going
                           to be used soon and is reclaimed first.
swapd_single_memcg_param   "<mem2zram> <zram2ufs> <refault>": the percentage of
                           the memory which may go to zram, the percentage of
                           that which may go to the eswap, and the percentage of
                           refaults from which on the memcg is left alone, or 0
                           to not look at the refaults
ub_ufs2zram_ratio          Percentage which force_swapin reads back
force_swapin               A write reads the memcg back from the eswap
force_swapout              A write moves the memcg from zram to the eswap
force_shrink_anon          0 reclaims the inactive pages, 1 all of them, any
                           other value is the number of pages
force_shrink_file          The same for the page cache
abort_shrink               1 stops force_shrink_anon and force_shrink_file
swap_stat                  Statistics of the memcg
=========================  ====================================================

These are in the root memory cgroup only:

=========================  ====================================================
avail_buffers              "<avail> <min> <high> <free swap>" in MB, see above
swapd_memcgs_param         Sets swapd_single_memcg_param by app score:
                           "<levels> [<min score> <max score> <mem2zram>
                           <zram2ufs> <refault>]...", up to 10 levels
swapd_pressure             "<eventfd> <level>" registers for a pressure event.
                           Only level 2, critical, is sent.
swapd_pid                  Pid of hybridswapd
zram_wm_ratio              Percentage of zram in use above which the eswap is
                           used
stored_wm_ratio            Percentage of the eswap in use above which it isn't
                           used any more
swapd_shrink_parameter     "<window in ms> <limit in MB>", how much hybridswapd
                           may reclaim at a time
=========================  ====================================================

Limitations
===========

- The data on the backing device is not encrypted. Put it on something that is,
  like a file on an encrypted file system.
- Only use the device for swap. Pages in the eswap can't be read through a file
  system on top of zram.
- As soon as the backing device is set, the zram device can't be reset any more.
- As a module it can't be unloaded, its cgroup files can't be removed.
- The parts which need the other drivers of OPLUS are off: hybridswapd doesn't
  stop when the display is off, and it doesn't know which app is in the
  foreground. Give that one a low score and a mem2zram of 0.
- With the multi-gen LRU, hybridswapd starts to reclaim the file pages of a
  memcg once there are no old anonymous ones left.
