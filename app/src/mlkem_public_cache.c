#include <string.h>
#include <zephyr/kernel.h>
#include "fpga_timing.h"
#include "mlkem_public_cache.h"

#ifdef CONFIG_WEARABLE_MLKEM_CACHE_BENCH
static uint64_t elapsed_ns[MLKEM_PROFILE_STAGES];
static bool profiling;
#endif

int wearable_mlkem_import_public(MlKemKey *key, const uint8_t *encoded, int prepare)
{
    int ret = wc_MlKemKey_Init(key, WC_ML_KEM_768, NULL, INVALID_DEVID);
    if (ret) {
        return ret;
    }
    ret = wc_MlKemKey_DecodePublicKey(key, encoded, WC_ML_KEM_768_PUBLIC_KEY_SIZE);
    if (!ret && prepare) {
        ret = wearable_mlkem_prepare_public(key);
    }
    if (ret) {
        wc_MlKemKey_Free(key);
    }
    return ret;
}

MlkemProfileTick wearable_mlkem_profile_start(void)
{
#ifdef CONFIG_WEARABLE_MLKEM_CACHE_BENCH
    if (profiling) {
        return fpga_now();
    }
#endif
    return 0;
}

void wearable_mlkem_profile_stop(enum mlkem_profile_stage stage, MlkemProfileTick begin)
{
#ifdef CONFIG_WEARABLE_MLKEM_CACHE_BENCH
    if (profiling) {
        elapsed_ns[stage] += fpga_elapsed_ns(begin);
    }
#endif
}

#ifdef CONFIG_WEARABLE_MLKEM_CACHE_BENCH
void wearable_mlkem_profile_enable(void)
{
    memset(elapsed_ns, 0, sizeof(elapsed_ns));
    profiling = true;
}

void wearable_mlkem_profile_read(uint64_t elapsed[MLKEM_PROFILE_STAGES])
{
    profiling = false;
    memcpy(elapsed, elapsed_ns, sizeof(elapsed_ns));
}
#endif
