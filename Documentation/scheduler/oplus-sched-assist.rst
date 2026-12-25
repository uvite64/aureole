.. SPDX-License-Identifier: GPL-2.0

=================================
Sched assist and the frame groups
=================================

These drivers give the threads which matter to the user the CPU first. They
are controlled by the userspace of ColorOS, OxygenOS and realme UI, which
finds out which threads these are. The drivers do nothing without it.

===========================  =============================================
oplus_bsp_frame_boost.ko     Tracks the load of the threads which draw a
                             frame as a group.
oplus_bsp_sched_assist.ko    Runs the ux tasks before the other tasks.
ua_cpu_ioctl.ko              The ioctls to set up the frame groups.
===========================  =============================================

The drivers only use vendor hooks. Load them in this order, and after the
scheduler module of the SoC vendor: both choose a CPU for a task which wakes
up, and the last one decides. The first two can not be unloaded.

They can also be built into the kernel. Then they start on their own once all
of the modules in CONFIG_OPLUS_SCHED_WAIT_MODULES are loaded, and the kernel log
says ``oplus_sched: started``. Until then the files below do not exist.

Sched assist
============

A ux task runs before all other fair tasks of its CPU, for a limited time.
It is placed on a CPU which does not run a realtime or another ux task. A task
which holds a kernel lock is not preempted for a few ticks
(CONFIG_LOCKING_PROTECT).

The files are in ``/proc/oplus_scheduler/sched_assist``:

sched_assist_enabled
    0 disables the driver.

sched_assist_scene
    What the user is doing, as a bit mask: 1 for the launch of an app, 2 for
    scrolling and so on. Add 128 to set a bit, or write only the bit to clear
    it. 0 clears all of them. It affects the choice of a CPU.

ux_task
    Write ``p <tid> <value>`` to change the type of a ux task, and ``r <tid>``
    to choose the task for the next read. The types are 1 (light), 2 (heavy),
    4 (animator) and 8 (camera). Add 128 to set a type, or write only the type
    to remove it. 0 removes all types but animator.

    The file also accepts ioctls, which return the new state.

ux_task_app
    The same ioctls for apps, limited to the threads of the caller.

im_flag, im_flag_app
    Write ``p <tid> <flag>`` to mark what a thread is used for. The flags are in
    ``enum IM_FLAG_TYPE``. Add 64 to remove a flag.

sched_impt_task
    Write ``fg <pid>``, ``fgLauncher <pid>`` or ``au <pid>`` to tell which app
    is in the foreground, or plays audio.

sched_disable_camera_ux
    1 ignores the state of the ux tasks with the im_flag 20, which are the
    threads of the camera HAL.

lowend_plat_opt
    1 keeps heavy ux tasks of the app in the foreground on the large CPUs.

debug_enabled
    A bit mask. 1 writes the state of the tasks to the trace buffer.

Every user may open the files, since apps use some of them. Only the system
(an app ID below 10000) may change threads of another process.

Frame groups
============

There are four groups: the app in the foreground, SurfaceFlinger, a game and
the input method. The members of a group run one after another to draw a
frame, so their load is added up and compared to the time until the next
frame is due. The app and the input method are kept on the cluster which is
fast enough.

``/proc/oplus_frame_boost`` has the files ``ctrl`` for the ioctls of apps,
``sys_ctrl`` for the ioctls of the system, ``info`` with the members of each
group, ``stune_boost`` to read and write the tunables, and ``game_ed_info``.
``/proc/oplus_cpu/ua_ctrl`` returns the load of the last two frames, and
``/proc/oplus_touch_boost/touch_info`` is 1 while the screen is touched.

The sysctls are in ``/proc/sys/fbg``. ``frame_boost_enabled`` turns the
placement on and off.

The groups can also raise the frequency of a CPU. This needs a cpufreq
governor which calls ``fbg_freq_policy_util()``, and has registered itself
with ``fbg_add_update_freq_hook()``. No governor in this tree does.
