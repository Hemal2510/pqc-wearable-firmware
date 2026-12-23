#include <stdbool.h>
#include <string.h>

#include "ntt_accelerator.h"
#include "fpga_bridge.h"

int ntt_accelerator_init(void)
{
    return fpga_bridge_init();
}

int ntt_compute(const uint16_t *poly_in, uint16_t *poly_out)
{
    return fpga_transform_poly(poly_in, poly_out, FPGA_FORWARD);
}

int ntt_roundtrip(const uint16_t *poly_in, uint16_t *poly_out)
{
    return fpga_transform_poly(poly_in, poly_out, FPGA_ROUNDTRIP);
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
