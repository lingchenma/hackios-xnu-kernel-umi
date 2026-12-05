#!/usr/bin/env python3
"""Check UMI CPU load hysteresis, temperature hysteresis, and hard caps."""
from pathlib import Path
import subprocess
import tempfile

DEV = Path(__file__).resolve().parents[1] / "overlays/xnu/files/bsd/dev"
CODE = r'''
#include <assert.h>
#include "umi_cpu_policy.h"
#include "umi_gpu_policy.h"

int main(void) {
    assert(umi_cpu_busy_percent(100, 20, 30) == 90);
    assert(umi_cpu_busy_percent(100, 20, 120) == 0);
    assert(umi_cpu_busy_percent(100, 20, 125) == 0);
    assert(umi_cpu_busy_percent(100, 20, 10) < 0);
    assert(umi_cpu_busy_percent(0, 20, 20) < 0);

    struct umi_cpu_battery_policy battery = {0};
    const uint64_t cool_ms = 15000;
    assert(!umi_cpu_battery_warm(&battery, 429, 0, cool_ms));
    assert(umi_cpu_battery_warm(&battery, 430, 250, cool_ms));
    assert(umi_cpu_battery_warm(&battery, 470, 500, cool_ms));
    for (uint64_t now = 750; now < 5750; now += 250)
        assert(umi_cpu_battery_warm(&battery, 250, now, cool_ms));
    assert(umi_cpu_battery_warm(&battery, 470, 5750, cool_ms));
    assert(battery.cool_deadline == 0);
    assert(umi_cpu_battery_warm(&battery, 410, 6000, cool_ms));
    assert(umi_cpu_battery_warm(&battery, 420, 20750, cool_ms));
    assert(battery.cool_deadline == 0);
    assert(umi_cpu_battery_warm(&battery, 400, 21000, cool_ms));
    assert(umi_cpu_battery_warm(&battery, -2730, 35750, cool_ms));
    assert(battery.cool_deadline == 0);
    assert(umi_cpu_battery_warm(&battery, 410, 36000, cool_ms));
    assert(umi_cpu_battery_warm(&battery, 410, 50750, cool_ms));
    assert(!umi_cpu_battery_warm(&battery, 410, 51000, cool_ms));
    assert(battery.cool_deadline == 0);
    assert(!umi_cpu_battery_warm(&battery, 420, 51250, cool_ms));
    assert(umi_cpu_battery_warm(&battery, 430, 51500, cool_ms));

    unsigned quiet = 0;
    assert(umi_cpu_target_row(8, 3, 12, 0, &quiet) == 8);
    assert(umi_cpu_target_row(8, 3, 12, 45, &quiet) == 8);
    assert(umi_cpu_target_row(8, 3, 12, 45, &quiet) == 6);
    assert(umi_cpu_target_row(6, 3, 12, 60, &quiet) == 6);
    assert(umi_cpu_target_row(6, 3, 12, 99, &quiet) == 9);
    assert(umi_cpu_target_row(9, 3, 10, 99, &quiet) == 10);
    assert(umi_cpu_target_row(9, 3, 5, 99, &quiet) == 5);
    assert(umi_cpu_target_row(5, 3, 0, 99, &quiet) == 0);
    assert(umi_cpu_target_row(0, 3, 2, 99, &quiet) == 2);
    assert(umi_cpu_target_row(2, 3, -1, 99, &quiet) == -1);
    assert(umi_cpu_target_row(6, 3, 12, 0, &quiet) == 6);
    assert(umi_cpu_target_row(6, 3, 12, -1, &quiet) == 6 && quiet == 0);

    /* display off: no floor, standby ceiling, never raised */
    int cap = 12, floor = 5;
    umi_cpu_standby_limits(false, 7, &cap, &floor);
    assert(cap == 12 && floor == 5);
    umi_cpu_standby_limits(true, 7, &cap, &floor);
    assert(cap == 7 && floor == 0);
    cap = 4; floor = 3;
    umi_cpu_standby_limits(true, 7, &cap, &floor);
    assert(cap == 4 && floor == 0);
    cap = 9; floor = 3;
    umi_cpu_standby_limits(true, -1, &cap, &floor);
    assert(cap == 9 && floor == 0);
    cap = -1; floor = 3;
    umi_cpu_standby_limits(true, 7, &cap, &floor);
    assert(cap == -1 && floor == 3);
    /* an idle group at the old 800 MHz floor walks down to row 0 while dark */
    quiet = 0;
    int row = 5;
    for (int tick = 0; tick < 12; tick++) row = umi_cpu_target_row(row, 0, 7, 2, &quiet);
    assert(row == 0);
    /* lit again: back to the floor at the next tick */
    assert(umi_cpu_target_row(0, 5, 12, 2, &quiet) == 5);

    /* GPU busy: 19.2 MHz ticks against the window */
    assert(umi_gpu_busy_percent(0, 100000000) == 0);
    assert(umi_gpu_busy_percent(960000, 100000000) == 50);      /* 50 ms of work in 100 ms */
    assert(umi_gpu_busy_percent(1920000, 100000000) == 100);
    assert(umi_gpu_busy_percent(9999999, 100000000) == 100);
    assert(umi_gpu_busy_percent(5, 0) < 0);

    /* GPU levels 1..5 (index 0 is "off" and never chosen) */
    unsigned light = 0;
    assert(umi_gpu_target_level(5, 1, 5, 0, &light) == 5);
    assert(umi_gpu_target_level(5, 1, 5, 0, &light) == 5);
    assert(umi_gpu_target_level(5, 1, 5, 0, &light) == 4);       /* three light samples: one down */
    int level = 4;
    for (int i = 0; i < 30; i++) level = umi_gpu_target_level(level, 1, 5, 2, &light);
    assert(level == 1);                                          /* idle: all the way down, never to 0 */
    assert(umi_gpu_target_level(1, 1, 5, 70, &light) == 2);      /* busy: one up */
    assert(umi_gpu_target_level(2, 1, 5, 95, &light) == 4);      /* very busy: two up */
    assert(umi_gpu_target_level(4, 1, 5, 95, &light) == 5);      /* never above the highest */
    assert(umi_gpu_target_level(3, 1, 5, 50, &light) == 3 && light == 0);   /* in between: stays */
    assert(umi_gpu_target_level(3, 1, 5, -1, &light) == 3 && light == 0);  /* no sample: stays */
    assert(umi_gpu_target_level(7, 1, 5, 0, &light) == 5);       /* out of range: clamped */
    assert(umi_gpu_target_level(0, 1, 5, 0, &light) == 1);
    assert(umi_gpu_target_level(3, 1, 0, 99, &light) == 3);      /* no table: untouched */
    /* a light sample interrupted by a busy one starts the count again */
    light = 0;
    assert(umi_gpu_target_level(3, 1, 5, 10, &light) == 3);
    assert(umi_gpu_target_level(3, 1, 5, 10, &light) == 3);
    assert(umi_gpu_target_level(3, 1, 5, 40, &light) == 3 && light == 0);
    assert(umi_gpu_target_level(3, 1, 5, 10, &light) == 3);

    assert(!umi_gpu_wants_memory(1, 1, 0));
    assert(umi_gpu_wants_memory(1, 1, 15));
    assert(umi_gpu_wants_memory(2, 1, 0));

    /* memory vote */
    assert(umi_ddr_wanted_vote(false, true, true, 16383, 1024) == 16383);
    assert(umi_ddr_wanted_vote(false, false, true, 16383, 1024) == 1024);
    assert(umi_ddr_wanted_vote(true, true, true, 16383, 1024) == 1024);     /* display off wins */
    assert(umi_ddr_wanted_vote(false, false, false, 16383, 1024) == 16383); /* ddr_demand=0 */
    assert(umi_ddr_wanted_vote(true, false, false, 16383, 1024) == 1024);
    assert(umi_ddr_wanted_vote(true, false, true, 16383, 0) == 16383);      /* ddr_low=0: never lower */
    assert(umi_ddr_wanted_vote(true, false, true, 800, 1024) == 800);       /* a low vote above the full one: ignored */
}
'''

with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / "policy.c"
    binary = source.with_suffix("")
    source.write_text(CODE)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(DEV),
                    str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("PASS: UMI CPU load, warm battery hysteresis, thermal cap, display-off standby limits, GPU speed, and memory vote")
