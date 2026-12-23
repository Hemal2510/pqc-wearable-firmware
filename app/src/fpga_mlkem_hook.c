/* FPGA NTT/INTT hook for wolfSSL ML-KEM (wc_mlkem_poly.c).
 * Forward: FPGA output == wolfSSL output (mod q).
 * Inverse: wolfSSL returns true_INTT * 2^16 mod q (Montgomery form),
 *          the FPGA returns true_INTT, so multiply by 2285 (= 2^16 mod q). */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <stdint.h>
#include <zephyr/sys/atomic.h>
#include "fpga_mlkem_hook.h"
#include "fpga_timing.h"

#include "ntt_accelerator.h"
#include "fpga_bridge.h"

LOG_MODULE_REGISTER(fpga_mlkem_hook, LOG_LEVEL_INF);

#define HK_Q     3329
#define HK_MONT  2285

static atomic_t fpga_enabled;
uint32_t g_fpga_ntt_calls;
uint32_t g_fpga_intt_calls;
uint32_t g_fpga_fallbacks;
uint32_t g_fpga_dot_calls;

static K_MUTEX_DEFINE(hk_lock);
static struct fpga_hook_time times;
static uint16_t hk_in[NTT_N];
static uint16_t hk_out[NTT_N];

void fpga_mlkem_set_enabled(int on)
{
    atomic_set(&fpga_enabled, on != 0);
}

int fpga_mlkem_enabled(void)
{
    return atomic_get(&fpga_enabled) != 0;
}

struct fpga_hook_time fpga_mlkem_get_time(void)
{
    k_mutex_lock(&hk_lock, K_FOREVER);
    struct fpga_hook_time snapshot = times;
    k_mutex_unlock(&hk_lock);
    return snapshot;
}

void fpga_mlkem_reset_time(void)
{
    k_mutex_lock(&hk_lock, K_FOREVER);
    times = (struct fpga_hook_time){0};
    k_mutex_unlock(&hk_lock);
}

static int run_fpga(const int16_t *r, bool inverse)
{
    fpga_timestamp_t begin = fpga_now();

    for (int i = 0; i < NTT_N; i++) {
        int32_t v = (int32_t)r[i] % HK_Q;
        if (v < 0) {
            v += HK_Q;
        }
        hk_in[i] = (uint16_t)v;
    }

    times.prepare_ns += fpga_elapsed_ns(begin);
    return fpga_transform_poly(hk_in, hk_out, inverse ? FPGA_INVERSE : FPGA_FORWARD);
}

/* Return 0 = r replaced with result, non-zero = r untouched, use software */
int fpga_mlkem_ntt(int16_t *r)
{
    int ret;

    fpga_timestamp_t begin = fpga_now();
    k_mutex_lock(&hk_lock, K_FOREVER);
    ret = run_fpga(r, 0);
    fpga_timestamp_t post = fpga_now();
    if (ret == 0) {
        for (int i = 0; i < NTT_N; i++) {
            r[i] = (int16_t)hk_out[i];
        }
        g_fpga_ntt_calls++;
    } else {
        g_fpga_fallbacks++;
        LOG_WRN("FPGA NTT failed (%d), software fallback", ret);
    }
    fpga_clear(hk_in, sizeof(hk_in));
    fpga_clear(hk_out, sizeof(hk_out));
    times.post_ns += fpga_elapsed_ns(post);
    times.total_ns += fpga_elapsed_ns(begin);
    k_mutex_unlock(&hk_lock);
    return ret;
}

int fpga_mlkem_invntt(int16_t *r)
{
    int ret;

    fpga_timestamp_t begin = fpga_now();
    k_mutex_lock(&hk_lock, K_FOREVER);
    ret = run_fpga(r, 1);
    fpga_timestamp_t post = fpga_now();
    if (ret == 0) {
        for (int i = 0; i < NTT_N; i++) {
            r[i] = (int16_t)(((uint32_t)hk_out[i] * HK_MONT) % HK_Q);
        }
        g_fpga_intt_calls++;
    } else {
        g_fpga_fallbacks++;
        LOG_WRN("FPGA INTT failed (%d), software fallback", ret);
    }
    fpga_clear(hk_in, sizeof(hk_in));
    fpga_clear(hk_out, sizeof(hk_out));
    times.post_ns += fpga_elapsed_ns(post);
    times.total_ns += fpga_elapsed_ns(begin);
    k_mutex_unlock(&hk_lock);
    return ret;
}

int fpga_mlkem_dot_inv(int16_t *r, const int16_t *a, const int16_t *b)
{
    fpga_timestamp_t begin = fpga_now();
    k_mutex_lock(&hk_lock, K_FOREVER);
    int ret = fpga_dot_inverse(a, b, hk_out);

    fpga_timestamp_t post = fpga_now();
    if (ret == 0) {
        // wolfSSL's pointwise R^-1 and inverse scaling by R cancel.
        for (unsigned int i = 0; i < NTT_N; i++) {
            r[i] = (int16_t)hk_out[i];
        }
        g_fpga_dot_calls++;
    } else {
        g_fpga_fallbacks++;
    }
    fpga_clear(hk_out, sizeof(hk_out));
    times.post_ns += fpga_elapsed_ns(post);
    times.total_ns += fpga_elapsed_ns(begin);
    k_mutex_unlock(&hk_lock);
    return ret;
}
