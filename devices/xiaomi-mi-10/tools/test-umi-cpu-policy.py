#!/usr/bin/env python3
"""Check UMI CPU load hysteresis, temperature hysteresis, and hard caps."""
from pathlib import Path
import subprocess
import tempfile

DEV = Path(__file__).resolve().parents[1] / "overlays/xnu/files/bsd/dev"
CODE = r'''
#include <assert.h>
#include "umi_cpu_policy.h"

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
}
'''

with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / "policy.c"
    binary = source.with_suffix("")
    source.write_text(CODE)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(DEV),
                    str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("PASS: UMI CPU load, warm battery hysteresis, and thermal cap")
