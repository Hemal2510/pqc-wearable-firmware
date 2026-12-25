#include <string.h>
#include <zephyr/logging/log.h>
#include "fpga_bridge.h"
#include "fpga_mlkem_hook.h"
#include "fpga_timing.h"
#include "mlkem_public_cache.h"

LOG_MODULE_REGISTER(mlkem_cache_bench, LOG_LEVEL_INF);

#define PK_SIZE WC_ML_KEM_768_PUBLIC_KEY_SIZE
#define CT_SIZE WC_ML_KEM_768_CIPHER_TEXT_SIZE
#define SS_SIZE WC_ML_KEM_SS_SZ
#define TRIALS 15

static MlKemKey generated, cached, control;
static uint8_t pk[PK_SIZE], expected_ct[CT_SIZE], actual_ct[CT_SIZE];
static uint8_t expected_ss[SS_SIZE], actual_ss[SS_SIZE];
static uint8_t seed[64], random_input[32];

static int run_key(WC_RNG *rng, unsigned int generation)
{
    const bool matrix = IS_ENABLED(CONFIG_WEARABLE_FPGA_MATRIX_BENCH);
    const bool full = IS_ENABLED(CONFIG_WEARABLE_FPGA_FULL_ENCAP);
    const unsigned int profile = !matrix ? 1 :
        (full ? 5 : (IS_ENABLED(CONFIG_WEARABLE_FPGA_MATRIX_RETAIN) ? 4 : 3));
    int ret = wc_MlKemKey_Init(&generated, WC_ML_KEM_768, NULL, INVALID_DEVID);
    if (ret) {
        return ret;
    }
    seed[0] = generation;
    ret = wc_MlKemKey_MakeKeyWithRandom(&generated, seed, sizeof(seed));
    if (!ret) {
        ret = wc_MlKemKey_EncodePublicKey(&generated, pk, sizeof(pk));
    }
    wc_MlKemKey_Free(&generated);
    if (ret) {
        return ret;
    }

    fpga_timestamp_t start = fpga_now();
    ret = wearable_mlkem_import_public(&cached, pk, 0);
    uint64_t import_us = fpga_elapsed_ns(start) / 1000;
    if (ret) {
        return ret;
    }
    start = fpga_now();
    ret = wearable_mlkem_prepare_public(&cached);
    LOG_INF("B%u key=%u decode_hash_us=%llu matrix_setup_us=%llu",
            profile, generation, import_us, fpga_elapsed_ns(start) / 1000);
    if (ret) {
        wc_MlKemKey_Free(&cached);
        return ret;
    }
    ret = wearable_mlkem_import_public(&control, pk, matrix);
    if (ret) {
        wc_MlKemKey_Free(&cached);
        return ret;
    }

    for (unsigned int trial = 0; trial < TRIALS; trial++) {
        start = fpga_now();
        ret = wc_RNG_GenerateBlock(rng, random_input, sizeof(random_input));
        uint64_t rng_us = fpga_elapsed_ns(start) / 1000;
        if (ret) {
            break;
        }
        /* Paired input is used only to verify equality and compare the APIs. */
        for (unsigned int order = 0; order < 2 && !ret; order++) {
            bool warm = ((trial + order) % 2) != 0;
            uint64_t elapsed[MLKEM_PROFILE_STAGES];
            fpga_mlkem_set_enabled(matrix && warm);
            fpga_stats_reset();
            wearable_mlkem_profile_enable();
            start = fpga_now();
            ret = wc_MlKemKey_EncapsulateWithRandom(warm ? &cached : &control,
                    warm ? actual_ct : expected_ct, warm ? actual_ss : expected_ss,
                    random_input, sizeof(random_input));
            uint64_t kem_us = fpga_elapsed_ns(start) / 1000;
            wearable_mlkem_profile_read(elapsed);
            fpga_mlkem_set_enabled(0);
            LOG_INF("B%u key=%u trial=%u candidate=%u rng_us=%llu kem_us=%llu status=%d",
                    profile, generation, trial, warm, rng_us, kem_us, ret);
            LOG_INF("B%u matrix_us=%llu sample_us=%llu poly_us=%llu encode_us=%llu", profile,
                    elapsed[MLKEM_PROFILE_MATRIX] / 1000, elapsed[MLKEM_PROFILE_NOISE] / 1000,
                    elapsed[MLKEM_PROFILE_POLY] / 1000, elapsed[MLKEM_PROFILE_ENCODING] / 1000);
            if (matrix && warm) {
                struct fpga_stats stats = fpga_stats_get();
                unsigned int completed = stats.operations[full ? 7 : 6];
                LOG_INF("B%u FPGA bytes=%llu frames=%u polls=%u jobs=%u errors=%u",
                        profile, stats.bytes, stats.frames, stats.status_frames,
                        completed, stats.errors);
                LOG_INF("B%u fpga_prepare_us=%llu upload_us=%llu load_ack_us=%llu command_us=%llu",
                        profile, stats.prepare_ns / 1000, stats.upload_ns / 1000,
                        stats.load_ack_ns / 1000, stats.command_ns / 1000);
                LOG_INF("B%u fpga_wait_us=%llu read_us=%llu decode_us=%llu cleanup_us=%llu commit_us=%llu",
                        profile, stats.wait_ns / 1000, stats.readback_ns / 1000, stats.decode_ns / 1000,
                        stats.cleanup_ns / 1000, stats.commit_ns / 1000);
                if (!ret && (completed != 1 || stats.errors)) {
                    ret = -EIO;
                }
            }
        }
        if (!ret && (memcmp(expected_ct, actual_ct, sizeof(actual_ct)) ||
                     memcmp(expected_ss, actual_ss, sizeof(actual_ss)))) {
            ret = -EBADMSG;
        }
        fpga_clear(random_input, sizeof(random_input));
        fpga_clear(expected_ss, sizeof(expected_ss));
        fpga_clear(actual_ss, sizeof(actual_ss));
        if (ret) {
            break;
        }
        /* Let the serial backend drain between pairs, outside all timers. */
        k_msleep(50);
    }
    wc_MlKemKey_Free(&control);
    wc_MlKemKey_Free(&cached);
    return ret;
}

void mlkem_cache_bench(void)
{
    WC_RNG rng;
    int ret = wc_InitRng(&rng);
    if (!ret) {
        ret = run_key(&rng, 1);
        if (!ret) {
            ret = run_key(&rng, 2);
        }
        wc_FreeRng(&rng);
    }
    if (ret) {
        LOG_ERR("ML-KEM public-data benchmark failed (%d)", ret);
    } else {
        LOG_INF("PASS ML-KEM-768 public-data benchmark");
    }
}
