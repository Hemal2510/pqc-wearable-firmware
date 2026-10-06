/* FPGA NTT/INTT hook for wolfSSL ML-KEM (wc_mlkem_poly.c).
 * Forward: FPGA output == wolfSSL output (mod q).
 * Inverse: wolfSSL returns true_INTT * 2^16 mod q (Montgomery form),
 *          the FPGA returns true_INTT, so multiply by 2285 (= 2^16 mod q). */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <stdint.h>

#include "ntt_accelerator.h"
#include "fpga_bridge.h"

LOG_MODULE_REGISTER(fpga_mlkem_hook, LOG_LEVEL_INF);

#define HK_Q     3329
#define HK_MONT  2285

int      g_fpga_ntt_enable;
uint32_t g_fpga_ntt_calls;
uint32_t g_fpga_intt_calls;
uint32_t g_fpga_fallbacks;

static K_MUTEX_DEFINE(hk_lock);
static uint16_t hk_in[NTT_N];
static uint16_t hk_out[NTT_N];

void fpga_mlkem_set_enabled(int on)
{
    g_fpga_ntt_enable = on;
}

static int run_fpga(const int16_t *r, int inverse)
{
    int ret;

    for (int i = 0; i < NTT_N; i++) {
        int32_t v = (int32_t)r[i] % HK_Q;
        if (v < 0) {
            v += HK_Q;
        }
        hk_in[i] = (uint16_t)v;
    }

    ret = fpga_write_poly(hk_in);
    if (ret < 0) { return ret; }

    ret = inverse ? fpga_start_inv() : fpga_start();
    if (ret < 0) { return ret; }

    ret = fpga_wait_done(100);
    if (ret < 0) { return ret; }

    ret = fpga_read_poly(hk_out);
    if (ret < 0) { return ret; }

    for (int i = 0; i < NTT_N; i++) {
        if (hk_out[i] >= HK_Q) {
            return -1;
        }
    }
    return 0;
}

/* Return 0 = r replaced with result, non-zero = r untouched, use software */
int fpga_mlkem_ntt(int16_t *r)
{
    int ret;

    k_mutex_lock(&hk_lock, K_FOREVER);
    ret = run_fpga(r, 0);
    if (ret == 0) {
        for (int i = 0; i < NTT_N; i++) {
            r[i] = (int16_t)hk_out[i];
        }
        g_fpga_ntt_calls++;
    } else {
        g_fpga_fallbacks++;
        LOG_WRN("FPGA NTT failed (%d), software fallback", ret);
    }
    k_mutex_unlock(&hk_lock);
    return ret;
}

int fpga_mlkem_invntt(int16_t *r)
{
    int ret;

    k_mutex_lock(&hk_lock, K_FOREVER);
    ret = run_fpga(r, 1);
    if (ret == 0) {
        for (int i = 0; i < NTT_N; i++) {
            r[i] = (int16_t)(((uint32_t)hk_out[i] * HK_MONT) % HK_Q);
        }
        g_fpga_intt_calls++;
    } else {
        g_fpga_fallbacks++;
        LOG_WRN("FPGA INTT failed (%d), software fallback", ret);
    }
    k_mutex_unlock(&hk_lock);
    return ret;
}
