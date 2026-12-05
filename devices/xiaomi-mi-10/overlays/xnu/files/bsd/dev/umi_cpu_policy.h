/* Demand-based EPSS policy for UMI. The thermal controller provides the hard cap. */
#ifndef UMI_CPU_POLICY_H
#define UMI_CPU_POLICY_H

#include <stdbool.h>
#include <stdint.h>

#define UMI_CPU_IDLE_SAMPLES 3u

static inline int
umi_cpu_busy_percent(uint64_t elapsed, uint64_t old_idle, uint64_t idle)
{
	if (!elapsed || idle < old_idle) return -1;
	uint64_t idle_delta = idle - old_idle;
	return idle_delta >= elapsed ? 0 : (int)(100 * (elapsed - idle_delta) / elapsed);
}

struct umi_cpu_battery_policy {
	uint64_t cool_deadline;
	bool warm;
};

static inline bool
umi_cpu_battery_warm(struct umi_cpu_battery_policy *policy, int battery_tenths,
    uint64_t now, uint64_t cool_interval)
{
	if (battery_tenths >= 430) policy->warm = true;

	/* The thermal worker reads a cached temperature more often than the
	 * charger refreshes it. Require elapsed time rather than a sample count. */
	if (!policy->warm || battery_tenths > 410 || battery_tenths < -2000) {
		policy->cool_deadline = 0;
	} else if (!policy->cool_deadline) {
		policy->cool_deadline = now + cool_interval;
	} else if (now >= policy->cool_deadline) {
		policy->warm = false;
		policy->cool_deadline = 0;
	}
	return policy->warm;
}

static inline int
umi_cpu_target_row(int current, int floor, int cap, int busy, unsigned *light_samples)
{
	if (cap < 0) return -1;
	if (floor > cap) floor = cap;
	if (current > cap || current < floor) {
		*light_samples = 0;
		return current > cap ? cap : floor;
	}
	if (busy >= 85) {
		*light_samples = 0;
		return cap - current < 3 ? cap : current + 3;
	}
	if (busy < 0 || busy > 45) {
		*light_samples = 0;
		return current;
	}
	if (++*light_samples < UMI_CPU_IDLE_SAMPLES) return current;
	*light_samples = 0;
	return current - floor < 2 ? floor : current - 2;
}

/*
 * Display off (standby): no frames to keep smooth, so no floor -- idle groups fall to the bottom
 * of their tables -- and a lower ceiling for whatever runs in the background. dark_cap is the row
 * of the standby ceiling (< 0: none). Never raises cap or floor.
 */
static inline void
umi_cpu_standby_limits(bool dark, int dark_cap, int *cap, int *floor)
{
	if (!dark || *cap < 0) return;
	if (dark_cap >= 0 && dark_cap < *cap) *cap = dark_cap;
	*floor = 0;
}

#endif
