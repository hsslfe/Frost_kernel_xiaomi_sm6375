#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Collect before and after the same workload on one boot. For example,
#   adb shell sh < "$script" > before.txt
# Repeat after app switching or an unplugged screen-off interval.
# Compare counter deltas over equal durations. No settings are changed.
# Missing files and unreadable counters are expected on some ROMs.

show_value()
{
	[ -f "$1" ] && [ -r "$1" ] || return 0
	if IFS= read -r value < "$1" || [ -n "$value" ]; then
		printf '%s %s\n' "$1" "$value"
	fi
}

printf 'Kernel %s\n' "$(uname -r)"
show_value /proc/uptime
grep -E '^(MemAvailable|SwapTotal|SwapFree|SwapCached|Dirty|Writeback|SReclaimable):' /proc/meminfo
events='pswpin|pswpout|pgmajfault|oom_kill|compact_stall|compact_fail'
groups='workingset_refault|allocstall|pgscan_|pgsteal_'
grep -E "^($events|($groups)[^ ]*) " /proc/vmstat
for resource in memory io cpu; do
	file=/proc/pressure/$resource
	[ -r "$file" ] || continue
	printf '%s\n' "$file"
	cat "$file"
done

for setting in swappiness page-cluster watermark_scale_factor; do
	show_value "/proc/sys/vm/$setting"
done
for dev in /sys/block/zram*; do
	[ -d "$dev" ] || continue
	for field in disksize comp_algorithm mm_stat io_stat; do
		show_value "$dev/$field"
	done
	if [ -r "$dev/debug_stat" ]; then
		printf '%s/debug_stat\n' "$dev"
		cat "$dev/debug_stat"
	fi
done
if command -v getprop >/dev/null 2>&1; then
	for key in ro.config.low_ram ro.lmk.use_psi ro.lmk.thrashing_limit \
		   ro.lmk.swap_free_low_percentage ro.lmk.psi_partial_stall_ms; do
		prop=$(getprop "$key")
		[ -z "$prop" ] || printf '%s %s\n' "$key" "$prop"
	done
fi

# The selected I/O scheduler is enclosed in brackets.
for file in /sys/block/sd*/queue/scheduler /sys/block/mmcblk*/queue/scheduler \
	    /sys/block/dm-*/queue/scheduler /sys/block/nvme*/queue/scheduler; do
	show_value "$file"
done
cpu=/sys/devices/system/cpu
for file in "$cpu"/sprd_rotation/* "$cpu"/cpuidle/current_governor* \
	    "$cpu"/cpufreq/policy*/scaling_governor \
	    "$cpu"/cpufreq/policy*/schedutil/rate_limit_us; do
	show_value "$file"
done
for state in "$cpu"/cpu[0-9]*/cpuidle/state*; do
	[ -r "$state/name" ] || continue
	for field in name usage time; do
		show_value "$state/$field"
	done
done
for field in status charge_counter capacity temp; do
	show_value "/sys/class/power_supply/battery/$field"
done
show_value /proc/uptime
