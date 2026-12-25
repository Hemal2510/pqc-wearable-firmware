#ifdef MLKEM_FPGA_TEST
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/wc_mlkem.h>

#include "fpga_bridge.h"
#include "fpga_mlkem_hook.h"
#include "fpga_timing.h"
#include "spi_manager.h"

LOG_MODULE_REGISTER(mlkem_fpga_test, LOG_LEVEL_INF);

#define PK_SZ WC_ML_KEM_768_PUBLIC_KEY_SIZE
#define SK_SZ WC_ML_KEM_768_PRIVATE_KEY_SIZE
#define CT_SZ WC_ML_KEM_768_CIPHER_TEXT_SIZE
#define SS_SZ 32
#define TRIALS 3

static K_SEM_DEFINE(fpga_diagnostics_ready, 0, 1);

void mlkem_fpga_test_start(void)
{
    k_sem_give(&fpga_diagnostics_ready);
}

struct kem_run {
    uint8_t pk[PK_SZ], sk[SK_SZ], ct[CT_SZ], ss_e[SS_SZ], ss_d[SS_SZ], ss_rejected[SS_SZ];
};

static struct kem_run software, hardware;
static MlKemKey key;
static uint8_t seed[64], msg[32];

static fpga_timestamp_t begin_operation(void)
{
    fpga_stats_reset();
    fpga_mlkem_reset_time();
    return fpga_now();
}

static void log_operation(unsigned int trial, bool hw, const char *phase, fpga_timestamp_t begin)
{
    uint64_t total = fpga_elapsed_ns(begin);
    struct fpga_stats bridge = fpga_stats_get();
    struct fpga_hook_time hook = fpga_mlkem_get_time();
    uint64_t residual = total > hook.total_ns ? total - hook.total_ns : 0;

    LOG_INF("KEM trial=%u hw=%u phase=%s total_us=%llu hook_us=%llu other_us=%llu",
            trial, hw, phase, total / 1000, hook.total_ns / 1000, residual / 1000);
    if (hw) {
        LOG_INF("FPGA prep_us=%llu upload_us=%llu command_us=%llu accept_seen_us=%llu",
                (hook.prepare_ns + bridge.prepare_ns) / 1000,
                bridge.upload_ns / 1000, bridge.command_ns / 1000,
                bridge.accept_status_ns / 1000);
        LOG_INF("FPGA wait_us=%llu read_us=%llu post_us=%llu scrub_us=%llu spi_us=%llu",
                bridge.wait_ns / 1000, bridge.readback_ns / 1000,
                (hook.post_ns + bridge.decode_ns) / 1000,
                bridge.cleanup_ns / 1000, bridge.spi_ns / 1000);
        LOG_INF("FPGA load_ack_us=%llu commit_wipe_us=%llu",
                bridge.load_ack_ns / 1000, bridge.commit_ns / 1000);
        LOG_INF("FPGA bytes=%llu frames=%u polls=%u operations=%u errors=%u recoveries=%u retries=0",
                bridge.bytes, bridge.frames, bridge.status_frames, bridge.completed,
                bridge.errors, bridge.recoveries);
        LOG_INF("FPGA forward=%u inverse=%u multiply=%u add=%u mac=%u",
                bridge.operations[1], bridge.operations[2], bridge.operations[3],
                bridge.operations[4], bridge.operations[5]);
        LOG_INF("FPGA op_wall_us forward=%llu inverse=%llu multiply=%llu add=%llu mac=%llu",
                bridge.commands_ns[1] / 1000, bridge.commands_ns[2] / 1000,
                bridge.commands_ns[3] / 1000, bridge.commands_ns[4] / 1000,
                bridge.commands_ns[5] / 1000);
    }
}

static int do_run(struct kem_run *r, unsigned int trial, bool hw)
{
    int ret = wc_MlKemKey_Init(&key, WC_ML_KEM_768, NULL, INVALID_DEVID);

    if (ret) {
        return ret;
    }

    fpga_timestamp_t begin = begin_operation();
    ret = wc_MlKemKey_MakeKeyWithRandom(&key, seed, sizeof(seed));
    log_operation(trial, hw, "keygen", begin);
    if (!ret) {
        ret = wc_MlKemKey_EncodePublicKey(&key, r->pk, sizeof(r->pk));
    }
    if (!ret) {
        ret = wc_MlKemKey_EncodePrivateKey(&key, r->sk, sizeof(r->sk));
    }
    if (!ret) {
        begin = begin_operation();
        ret = wc_MlKemKey_EncapsulateWithRandom(&key, r->ct, r->ss_e, msg, sizeof(msg));
        log_operation(trial, hw, "encaps", begin);
    }
    if (!ret) {
        begin = begin_operation();
        ret = wc_MlKemKey_Decapsulate(&key, r->ss_d, r->ct, sizeof(r->ct));
        log_operation(trial, hw, "decaps", begin);
    }
    if (!ret) {
        r->ct[0] ^= 1;
        begin = begin_operation();
        ret = wc_MlKemKey_Decapsulate(&key, r->ss_rejected, r->ct, sizeof(r->ct));
        log_operation(trial, hw, "reject", begin);
        r->ct[0] ^= 1;
    }
    wc_MlKemKey_Free(&key);
    return ret;
}

static int run_case(struct kem_run *run, unsigned int trial, bool hw)
{
    fpga_mlkem_set_enabled(hw);
    int ret = do_run(run, trial, hw);

    fpga_mlkem_set_enabled(0);
    return ret;
}

static bool match(void)
{
    return !memcmp(software.pk, hardware.pk, PK_SZ) &&
           !memcmp(software.sk, hardware.sk, SK_SZ) &&
           !memcmp(software.ct, hardware.ct, CT_SZ) &&
           !memcmp(software.ss_e, hardware.ss_e, SS_SZ) &&
           !memcmp(software.ss_d, hardware.ss_d, SS_SZ) &&
           !memcmp(software.ss_e, software.ss_d, SS_SZ) &&
           !memcmp(software.ss_rejected, hardware.ss_rejected, SS_SZ) &&
           memcmp(software.ss_e, software.ss_rejected, SS_SZ) != 0;
}

static void test_thread(void *a, void *b, void *c)
{
    const bool fused = IS_ENABLED(CONFIG_WEARABLE_FPGA_FUSED_DEC);
    unsigned int passing = 0;

    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    k_sem_take(&fpga_diagnostics_ready, K_FOREVER);
    LOG_INF("FPGA benchmark requested SPI rate=%u Hz", spi_manager_get_frequency());

    for (unsigned int trial = 0; trial < TRIALS; trial++) {
        for (unsigned int i = 0; i < sizeof(seed); i++) {
            seed[i] = (uint8_t)(i + 53 * trial);
        }
        for (unsigned int i = 0; i < sizeof(msg); i++) {
            msg[i] = (uint8_t)(0xa0 + i + 29 * trial);
        }
        g_fpga_ntt_calls = g_fpga_intt_calls = g_fpga_fallbacks = g_fpga_dot_calls = 0;

        bool hardware_first = (trial & 1) != 0;
        int first = run_case(hardware_first ? &hardware : &software, trial, hardware_first);
        int second = run_case(hardware_first ? &software : &hardware, trial, !hardware_first);
        LOG_INF("trial=%u NTT=%u INTT=%u resident=%u fallbacks=%u",
                trial, g_fpga_ntt_calls, g_fpga_intt_calls, g_fpga_dot_calls, g_fpga_fallbacks);

        bool accepted = first == 0 && second == 0 && match() && g_fpga_fallbacks == 0 &&
                        g_fpga_ntt_calls == (fused ? 12 : 18) &&
                        g_fpga_intt_calls == (fused ? 12 : 14) &&
                        g_fpga_dot_calls == (fused ? 2 : 0);
        fpga_clear(&software, sizeof(software));
        fpga_clear(&hardware, sizeof(hardware));
        if (!accepted) {
            LOG_ERR("FPGA ML-KEM comparison failed trial=%u status=%d/%d", trial, first, second);
            break;
        }
        passing++;
    }

    if (passing == TRIALS) {
        LOG_INF("PASS FPGA ML-KEM-768 trials=%u (including implicit rejection)", passing);
    } else {
        LOG_ERR("FAIL FPGA ML-KEM-768 trials=%u/%u", passing, TRIALS);
    }
}

K_THREAD_DEFINE(mlkem_fpga_test_tid, 32768, test_thread, NULL, NULL, NULL, 10, 0, 0);
#endif
