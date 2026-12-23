#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>

#include "fpga_bridge.h"
#include "spi_manager.h"

LOG_MODULE_REGISTER(fpga_sweep, LOG_LEVEL_INF);

#define REPS 5

/* 1 = when the sweep ends, leave burst mode ON at the fastest clock that passed,
 *     so the ML-KEM test that starts afterwards measures the end-to-end gain.
 * 0 = restore the old per-coefficient protocol at 250 kHz.                      */
#define LEAVE_BEST_FOR_MLKEM 1

/* nRF SPIM only has fixed steps (anything else rounds down).
 * 4 MHz is a probe: the v5 slave is expected to fail there (MISO needs 250 ns). */
static const uint32_t freqs[] = { 250000, 500000, 1000000, 2000000, 4000000 };

static uint16_t in[FPGA_NUM_COEFFS];
static uint16_t ref[FPGA_NUM_COEFFS];
static uint16_t out[FPGA_NUM_COEFFS];

static int one_ntt(void)
{
    int ret = fpga_write_poly(in);

    if (!ret) { ret = fpga_start(); }
    if (!ret) { ret = fpga_wait_done(100); }
    if (!ret) { ret = fpga_read_poly(out); }

    return ret;
}

void fpga_clock_sweep(void)
{
    uint32_t best_hz = 0;

    for (int i = 0; i < FPGA_NUM_COEFFS; i++)
    {
        in[i] = (uint16_t)((i * 17 + 5) % 3329);
    }

    LOG_INF("=== SPI sweep: row 0 = old protocol @250 kHz (reference), then burst mode ===");

    /* ---- reference with the verified path ---- */
    fpga_bridge_set_burst(false);
    spi_manager_set_frequency(250000);
    fpga_stats_reset();

    uint32_t c0 = k_cycle_get_32();
    int ret = one_ntt();
    uint32_t ref_us = k_cyc_to_us_floor32(k_cycle_get_32() - c0);

    if (ret < 0)
    {
        LOG_ERR("reference NTT failed (%d): stop", ret);
        return;
    }
    memcpy(ref, out, sizeof(ref));
    LOG_INF("row 0: old protocol 250 kHz: one NTT round trip = %u us", (unsigned)ref_us);

    /* ---- burst mode, one level at a time ---- */
    fpga_bridge_set_burst(true);

    for (size_t f = 0; f < ARRAY_SIZE(freqs); f++)
    {
        uint32_t hz = freqs[f];
        int mismatches = 0;
        bool failed = false;

        spi_manager_set_frequency(hz);
        (void)fpga_soft_reset();
        fpga_stats_reset();

        c0 = k_cycle_get_32();

        for (int r = 0; r < REPS && !failed; r++)
        {
            memset(out, 0, sizeof(out));

            ret = one_ntt();
            if (ret < 0)
            {
                LOG_ERR("burst %u Hz: transfer error %d", (unsigned)hz, ret);
                failed = true;
                break;
            }

            for (int i = 0; i < FPGA_NUM_COEFFS; i++)
            {
                if (out[i] != ref[i]) { mismatches++; }
            }
        }

        uint32_t total_us = k_cyc_to_us_floor32(k_cycle_get_32() - c0);
        uint32_t load_us, core_us, read_us, frames;

        fpga_stats_get(&load_us, &core_us, &read_us, &frames);

        LOG_INF("--- burst %u Hz: mismatches %d / %d ---", (unsigned)hz, mismatches, REPS * FPGA_NUM_COEFFS);
        LOG_INF("    per NTT: load %u us | core %u us | read %u us | round trip %u us | frames %u",
                (unsigned)(load_us / REPS), (unsigned)(core_us / REPS), (unsigned)(read_us / REPS),
                (unsigned)(total_us / REPS), (unsigned)(frames / REPS));

        if (failed || mismatches)
        {
            LOG_WRN("burst %u Hz FAILED, so the ceiling is the level before it. "
                    "(a wrong result here needs the v5 bitstream; with v4 every burst fails)", (unsigned)hz);
            (void)fpga_soft_reset();
            break;
        }

        best_hz = hz;
    }

    /* ---- final state ---- */
    if (LEAVE_BEST_FOR_MLKEM && best_hz)
    {
        spi_manager_set_frequency(best_hz);
        fpga_bridge_set_burst(true);
        LOG_INF("=== sweep done: burst mode stays ON at %u Hz for the ML-KEM test ===", (unsigned)best_hz);
    }
    else
    {
        fpga_bridge_set_burst(false);
        spi_manager_set_frequency(250000);
        LOG_INF("=== sweep done: back to the old protocol at 250 kHz ===");
    }
}