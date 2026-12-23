#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "fpga_bridge.h"
#include "ntt_accelerator.h"

LOG_MODULE_REGISTER(fpga_sweep, LOG_LEVEL_INF);

static uint16_t input[NTT_N], expected[NTT_N], actual[NTT_N];

void fpga_clock_sweep(void)
{
    static const uint32_t rates[] = {250000, 500000, 1000000, 2000000, 4000000};
    uint32_t accepted = 0;

    for (size_t rate = 0; rate < ARRAY_SIZE(rates); rate++) {
        int ret = fpga_bridge_set_frequency(rates[rate]);

        if (!ret) {
            ret = fpga_bridge_init();
        }
        fpga_stats_reset();
        for (uint32_t seed = 1; !ret && seed <= 8; seed++) {
            uint32_t state = seed;
            for (size_t i = 0; i < NTT_N; i++) {
                state = state * 1664525u + 1013904223u;
                input[i] = (state >> 8) % NTT_Q;
            }
            ntt_reference(input, expected);
            ret = ntt_compute(input, actual);
            if (!ret && memcmp(actual, expected, sizeof(actual))) {
                ret = -EBADMSG;
            }
            if (!ret) {
                ret = ntt_roundtrip(input, actual);
            }
            if (!ret && memcmp(actual, input, sizeof(actual))) {
                ret = -EBADMSG;
            }
        }
        struct fpga_stats stats = fpga_stats_get();

        LOG_INF("SPI requested=%u status=%d frames=%u bytes=%llu operations=%u",
                rates[rate], ret, stats.frames, (unsigned long long)stats.bytes,
                stats.completed);
        if (ret) {
            break;
        }
        accepted = rates[rate];
    }

    // Diagnostics never promote a requested frequency to the firmware default.
    fpga_bridge_set_frequency(rates[0]);
    int ret = fpga_bridge_init();
    LOG_INF("Highest passing requested rate=%u; restored 250 kHz, status=%d",
            accepted, ret);
}
