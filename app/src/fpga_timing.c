#include <errno.h>
#include <zephyr/drivers/counter.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>

#include "fpga_timing.h"

static const struct device *const timer = DEVICE_DT_GET(DT_NODELABEL(timer2));
static bool timer_ready;
static uint32_t frequency = CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC;

int fpga_timing_init(void)
{
    if (!device_is_ready(timer)) {
        return -ENODEV;
    }

    int ret = counter_start(timer);
    if (!ret) {
        frequency = counter_get_frequency(timer);
        timer_ready = true;
    }
    return ret;
}

fpga_timestamp_t fpga_now(void)
{
    if (!timer_ready) {
        return k_cycle_get_32();
    }

    // The nrfx driver uses a single capture channel for reads.
    unsigned int key = irq_lock();
    uint32_t ticks = 0;
    (void)counter_get_value(timer, &ticks);
    irq_unlock(key);
    return ticks;
}

uint64_t fpga_elapsed_ns(fpga_timestamp_t begin)
{
    return ((uint64_t)(fpga_now() - begin) * NSEC_PER_SEC) / frequency;
}
