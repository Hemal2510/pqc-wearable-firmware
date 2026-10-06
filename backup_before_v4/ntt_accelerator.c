#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>
#include <stdbool.h>

#include "ntt_accelerator.h"
#include "fpga_bridge.h"

LOG_MODULE_REGISTER(ntt_accelerator, LOG_LEVEL_INF);

/*
 * The FPGA's controller sets its DONE flag when an NTT finishes but never
 * clears it when the next one starts, so on every run after the first the
 * flag is already set. In that case we cannot poll; we wait a fixed time
 * that is far longer than one NTT takes (about 0.2 ms).
 */
#define NTT_STALE_DONE_WAIT_US  2000

/* ---- Init ------------------------------------------------------------- */
int ntt_accelerator_init(void)
{
    int ret;

    LOG_INF("Initializing NTT Accelerator...");

    ret = fpga_bridge_init();
    if (ret < 0)
    {
        LOG_ERR("FPGA bridge init failed (%d)", ret);
        return ret;
    }

    LOG_INF("NTT Accelerator ready");

    return 0;
}

/* ---- NTT on the FPGA ----------------------------------------------------- */
int ntt_compute(const uint16_t *poly_in, uint16_t *poly_out)
{
    uint8_t st = 0;
    int ret;

    ret = fpga_read_status(&st);
    if (ret < 0)
    {
        return ret;
    }

    bool stale_done = (st & FPGA_STATUS_DONE) != 0;

    ret = fpga_write_poly(poly_in);
    if (ret < 0)
    {
        LOG_ERR("Failed to load polynomial into FPGA");
        return ret;
    }

    ret = fpga_start();
    if (ret < 0)
    {
        LOG_ERR("Failed to start FPGA NTT");
        return ret;
    }

    if (stale_done)
    {
        k_busy_wait(NTT_STALE_DONE_WAIT_US);
    }
    else
    {
        ret = fpga_wait_done(100);
        if (ret < 0)
        {
            LOG_ERR("FPGA NTT did not finish");
            return ret;
        }
    }

    ret = fpga_read_poly(poly_out);
    if (ret < 0)
    {
        LOG_ERR("Failed to read NTT result from FPGA");
        return ret;
    }

    return 0;
}

/* ---- forward + inverse inside the FPGA ----------------------------------------- */
int ntt_roundtrip(const uint16_t *poly_in, uint16_t *poly_out)
{
    int ret = fpga_write_poly(poly_in);
    if (ret < 0)
    {
        return ret;
    }

    ret = fpga_start();
    if (ret < 0)
    {
        return ret;
    }

    ret = fpga_wait_done(100);
    if (ret < 0)
    {
        LOG_ERR("forward NTT did not finish");
        return ret;
    }

    ret = fpga_start_inv();
    if (ret < 0)
    {
        return ret;
    }

    ret = fpga_wait_done(100);
    if (ret < 0)
    {
        LOG_ERR("inverse NTT did not finish");
        return ret;
    }

    return fpga_read_poly(poly_out);
}

/* ---- Software reference: FIPS 203, Algorithm 9 ------------------------------ */
static uint16_t zetas[128];
static bool     zetas_ready;

static uint16_t modpow(uint32_t base, uint32_t exp)
{
    uint32_t result = 1;

    base %= NTT_Q;

    while (exp)
    {
        if (exp & 1)
        {
            result = (result * base) % NTT_Q;
        }

        base = (base * base) % NTT_Q;
        exp >>= 1;
    }

    return (uint16_t)result;
}

static uint8_t bitrev7(uint8_t x)
{
    uint8_t r = 0;

    for (int i = 0; i < 7; i++)
    {
        r = (uint8_t)((r << 1) | ((x >> i) & 1));
    }

    return r;
}

static void zetas_init(void)
{
    /* zetas[i] = 17^BitRev7(i) mod 3329  (17 is the 256th root of unity) */
    for (int i = 0; i < 128; i++)
    {
        zetas[i] = modpow(17, bitrev7((uint8_t)i));
    }

    zetas_ready = true;
}

void ntt_reference(const uint16_t *poly_in, uint16_t *poly_out)
{
    uint16_t f[NTT_N];
    unsigned k = 1;

    if (!zetas_ready)
    {
        zetas_init();
    }

    memcpy(f, poly_in, sizeof(f));

    for (unsigned len = 128; len >= 2; len >>= 1)
    {
        for (unsigned start = 0; start < NTT_N; start += 2 * len)
        {
            uint32_t zeta = zetas[k++];

            for (unsigned j = start; j < start + len; j++)
            {
                uint32_t t = (zeta * f[j + len]) % NTT_Q;

                f[j + len] = (uint16_t)((f[j] + NTT_Q - t) % NTT_Q);
                f[j]       = (uint16_t)((f[j] + t) % NTT_Q);
            }
        }
    }

    memcpy(poly_out, f, sizeof(f));
}
