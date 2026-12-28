#include <zephyr/random/random.h>
#include <zephyr/sys/util.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include "measurement_gpio.h"

BUILD_ASSERT(IS_ENABLED(CONFIG_CSPRNG_ENABLED) &&
             !IS_ENABLED(CONFIG_TEST_RANDOM_GENERATOR));

int wearable_crypto_seed(unsigned char *output, unsigned int size)
{
    if (!IS_ENABLED(CONFIG_WEARABLE_CRYPTO_BENCHMARK)) {
        measurement_crypto_set(MEASUREMENT_CRYPTO_ENTROPY, true);
    }
    int ret = sys_csrand_get(output, size);
    if (!IS_ENABLED(CONFIG_WEARABLE_CRYPTO_BENCHMARK)) {
        measurement_crypto_set(MEASUREMENT_CRYPTO_ENTROPY, false);
    }
    return ret == 0 ? 0 : RNG_FAILURE_E;
}
