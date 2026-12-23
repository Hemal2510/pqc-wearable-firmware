#ifdef MLKEM_FPGA_TEST
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/wc_mlkem.h>

#include "ntt_accelerator.h"
#include "fpga_bridge.h"
#include "fpga_mlkem_hook.h"

LOG_MODULE_REGISTER(mlkem_fpga_test, LOG_LEVEL_INF);

/* If crypto_manager.c passes a different type to wc_MlKemKey_Init, change this */
#ifndef TEST_KEM_TYPE
#define TEST_KEM_TYPE   WC_ML_KEM_768
#endif

#define PK_SZ   WC_ML_KEM_768_PUBLIC_KEY_SIZE
#define SK_SZ   WC_ML_KEM_768_PRIVATE_KEY_SIZE
#define CT_SZ   1088
#define SS_SZ   32
#define SEED_SZ 64
#define MSG_SZ  32

static K_SEM_DEFINE(fpga_diagnostics_ready, 0, 1);

void mlkem_fpga_test_start(void)
{
    k_sem_give(&fpga_diagnostics_ready);
}

typedef struct {
    uint8_t  pk[PK_SZ];
    uint8_t  sk[SK_SZ];
    uint8_t  ct[CT_SZ];
    uint8_t  ss_e[SS_SZ];
    uint8_t  ss_d[SS_SZ];
    uint32_t t_key, t_enc, t_dec;
} kem_run_t;

static kem_run_t run_sw, run_hw;
static MlKemKey  key;
static uint8_t   seed[SEED_SZ], msg[MSG_SZ];

static int do_run(kem_run_t *r)
{
    int ret;
    uint32_t t0;

    ret = wc_MlKemKey_Init(&key, TEST_KEM_TYPE, NULL, INVALID_DEVID);
    if (ret) { LOG_ERR("Init %d", ret); return ret; }

    t0 = k_uptime_get_32();
    ret = wc_MlKemKey_MakeKeyWithRandom(&key, seed, SEED_SZ);
    r->t_key = k_uptime_get_32() - t0;
    if (ret) { LOG_ERR("MakeKey %d", ret); goto out; }

    ret = wc_MlKemKey_EncodePublicKey(&key, r->pk, PK_SZ);
    if (ret) { LOG_ERR("EncodePk %d", ret); goto out; }
    ret = wc_MlKemKey_EncodePrivateKey(&key, r->sk, SK_SZ);
    if (ret) { LOG_ERR("EncodeSk %d", ret); goto out; }

    t0 = k_uptime_get_32();
    ret = wc_MlKemKey_EncapsulateWithRandom(&key, r->ct, r->ss_e, msg, MSG_SZ);
    r->t_enc = k_uptime_get_32() - t0;
    if (ret) { LOG_ERR("Encaps %d", ret); goto out; }

    t0 = k_uptime_get_32();
    ret = wc_MlKemKey_Decapsulate(&key, r->ss_d, r->ct, CT_SZ);
    r->t_dec = k_uptime_get_32() - t0;
    if (ret) { LOG_ERR("Decaps %d", ret); goto out; }
out:
    wc_MlKemKey_Free(&key);
    return ret;
}

static int cmp(const char *name, const uint8_t *a, const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) {
            LOG_ERR("  %-6s MISMATCH at byte %u (sw=%02x fpga=%02x)",
                    name, (unsigned)i, a[i], b[i]);
            return 1;
        }
    }
    LOG_INF("  %-6s identical (%u bytes)", name, (unsigned)n);
    return 0;
}

static void test_thread(void *a, void *b, void *c)
{
    int bad = 0;

    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    k_sem_take(&fpga_diagnostics_ready, K_FOREVER);

    for (int i = 0; i < SEED_SZ; i++) { seed[i] = (uint8_t)i; }
    for (int i = 0; i < MSG_SZ;  i++) { msg[i]  = (uint8_t)(0xA0 + i); }

    LOG_INF("=== ML-KEM-768 FPGA vs software test ===");

    if (ntt_accelerator_init() < 0) {
        LOG_ERR("FPGA init failed");
        return;
    }

    /* ---- software ---- */
    fpga_mlkem_set_enabled(0);
    LOG_INF("software run...");
    if (do_run(&run_sw)) { return; }
    LOG_INF("software: keygen %u ms, encaps %u ms, decaps %u ms",
            run_sw.t_key, run_sw.t_enc, run_sw.t_dec);
    bad += cmp("sw ss", run_sw.ss_e, run_sw.ss_d, SS_SZ);

    /* ---- FPGA ---- */
    g_fpga_ntt_calls = g_fpga_intt_calls = g_fpga_fallbacks = g_fpga_dot_calls = 0;
    fpga_mlkem_set_enabled(1);
    LOG_INF("FPGA run (slow, SPI is still 250 kHz)...");
    if (do_run(&run_hw)) {
        fpga_mlkem_set_enabled(0);
        fpga_clear(&run_sw, sizeof(run_sw));
        fpga_clear(&run_hw, sizeof(run_hw));
        return;
    }
    fpga_mlkem_set_enabled(0);
    LOG_INF("fpga: keygen %u ms, encaps %u ms, decaps %u ms",
            run_hw.t_key, run_hw.t_enc, run_hw.t_dec);
    LOG_INF("fpga calls: NTT=%u INTT=%u resident dot=%u fallbacks=%u",
            g_fpga_ntt_calls, g_fpga_intt_calls, g_fpga_dot_calls, g_fpga_fallbacks);

    /* ---- compare ---- */
    LOG_INF("--- comparison ---");
    bad += cmp("hw ss", run_hw.ss_e, run_hw.ss_d, SS_SZ);
    bad += cmp("pk",    run_sw.pk,   run_hw.pk,   PK_SZ);
    bad += cmp("sk",    run_sw.sk,   run_hw.sk,   SK_SZ);
    bad += cmp("ct",    run_sw.ct,   run_hw.ct,   CT_SZ);
    bad += cmp("ss_e",  run_sw.ss_e, run_hw.ss_e, SS_SZ);
    bad += cmp("ss_d",  run_sw.ss_d, run_hw.ss_d, SS_SZ);

    const bool fused = IS_ENABLED(CONFIG_WEARABLE_FPGA_FUSED_DEC);

    if (bad == 0 && g_fpga_fallbacks == 0 && g_fpga_dot_calls == (fused ? 1 : 0) &&
        g_fpga_ntt_calls == (fused ? 9 : 12) && g_fpga_intt_calls == (fused ? 8 : 9)) {
        LOG_INF("*** PASS: FPGA-assisted ML-KEM-768 is byte-exact ***");
    } else {
        LOG_ERR("*** FAIL: %d mismatches, %u fallbacks ***", bad, g_fpga_fallbacks);
    }
    fpga_clear(&run_sw, sizeof(run_sw));
    fpga_clear(&run_hw, sizeof(run_hw));
}

K_THREAD_DEFINE(mlkem_fpga_test_tid, 32768, test_thread,
                NULL, NULL, NULL, 10, 0, 0);
#endif /* MLKEM_FPGA_TEST */
