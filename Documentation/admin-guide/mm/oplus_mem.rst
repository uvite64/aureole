.. SPDX-License-Identifier: GPL-2.0

===============
/proc/oplus_mem
===============

The memory management drivers in drivers/oplus/mm have their settings in
/proc/oplus_mem. Each file is there only if its driver is loaded.

swappiness_para
===============

``CONFIG_OPLUS_FEATURE_ZRAM_OPT``. The driver replaces ``vm.swappiness`` and the
swappiness of the memory cgroups as soon as it is loaded::

	# cat /proc/oplus_mem/swappiness_para
	vm_swappiness: 160
	direct_swappiness: 60
	swapd_swappiness: 200

``vm_swappiness`` is for kswapd, and ``direct_swappiness`` for everyone else who
reclaims memory. ``swapd_swappiness`` isn't used at the moment. The values are
from 0 to 200, and are written one at a time::

	# echo vm_swappiness=180 > /proc/oplus_mem/swappiness_para

This works with the multi-gen LRU as well. The other part of the driver, which
changes the ratio of inactive to active pages, only affects the classic LRU.

fragmentation_index
===================

``CONFIG_PROACTIVE_COMPACT``. Tells whether the free memory is too fragmented::

	# cat /proc/oplus_mem/fragmentation_index
	0 4 20

The first number is 1 if it is time to compact the memory, for example with
/proc/sys/vm/compact_memory. The second one is the order of the allocations
which should succeed, and the third one is how early to compact, from 0 to 100.
They are set with ``compaction_hpage_order=`` and ``compaction_proactiveness=``.

alloc_adjust_ctrl, kswapd_debug, kswapd_load_stat
=================================================

``CONFIG_OPLUS_FEATURE_KSWAPD_OPT``. Writing 1 turns these on, and 0 off:

alloc_adjust_ctrl
	DMA and kvmalloc allocations above order 3 fall back to smaller pages
	right away, instead of reclaiming memory first.

kswapd_debug
	Counts the allocations of each order which found no free page at first.

kswapd_load_stat
	Measures the CPU time kswapd spends for each order.
