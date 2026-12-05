/*
 * UMI's demand policies for the Adreno 650's speed and the memory bus vote. Pure functions, no
 * kernel state: tested on the host by devices/xiaomi-mi-10/tools/test-umi-cpu-policy.py.
 *
 * The GPU (hakios.adreno.c) is sampled every UMI_GPU_SAMPLE_MS: how much of that time its 3D
 * core spent on submissions, by its own clock (the always-on counter it writes at both ends of
 * every submission). The level is an index into the GMU's table of speeds; index 0 is "off" and
 * never asked for.
 */
#ifndef UMI_GPU_POLICY_H
#define UMI_GPU_POLICY_H

#include <stdbool.h>
#include <stdint.h>

#define UMI_GPU_SAMPLE_MS       100u
#define UMI_GPU_IDLE_SAMPLES    3u      /* light samples in a row before one level down */
#define UMI_GPU_UP              65      /* % busy: one level up */
#define UMI_GPU_JUMP            90      /* % busy: two levels up */
#define UMI_GPU_LIGHT           30      /* % busy: counts towards a level down */
#define UMI_GPU_MEMORY_BUSY     15      /* % busy from which the GPU asks for the memory's full speed */

/* Busy percent from the core's 19.2 MHz ticks of work in `window_ns`; -1 without a window. */
static inline int
umi_gpu_busy_percent(uint64_t work_ticks, uint64_t window_ns)
{
	if (window_ns == 0) return -1;
	/* ticks at 19.2 MHz to ns: * 1000 / 19.2 = * 625 / 12 */
	uint64_t work_ns = work_ticks * 625 / 12;
	return work_ns >= window_ns ? 100 : (int)(100 * work_ns / window_ns);
}

static inline int
umi_gpu_target_level(int current, int lowest, int highest, int busy, unsigned *light_samples)
{
	if (highest < lowest) return current;
	if (current > highest || current < lowest) {
		*light_samples = 0;
		return current > highest ? highest : lowest;
	}
	if (busy >= UMI_GPU_JUMP) {
		*light_samples = 0;
		return highest - current < 2 ? highest : current + 2;
	}
	if (busy >= UMI_GPU_UP) {
		*light_samples = 0;
		return current < highest ? current + 1 : highest;
	}
	if (busy < 0 || busy > UMI_GPU_LIGHT) {
		*light_samples = 0;
		return current;
	}
	if (++*light_samples < UMI_GPU_IDLE_SAMPLES) return current;
	*light_samples = 0;
	return current > lowest ? current - 1 : lowest;
}

/* Whether the GPU's state is a reason for the memory's full speed. */
static inline bool
umi_gpu_wants_memory(int level, int lowest, int busy)
{
	return level > lowest || busy >= UMI_GPU_MEMORY_BUSY;
}

/*
 * The memory vote (hakios.cpufreq.c): the full vote while the display is on and something has
 * been busy (GPU or CPU) within the hold time, the low one otherwise. `on_demand` false keeps the
 * full vote whenever the display is on (boot-arg ddr_demand=0, the behaviour before).
 */
static inline uint32_t
umi_ddr_wanted_vote(bool dark, bool busy, bool on_demand, uint32_t full, uint32_t low)
{
	if (low == 0 || low >= full) return full;
	if (dark) return low;
	return busy || !on_demand ? full : low;
}

#endif
