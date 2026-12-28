#ifndef MEASUREMENT_GPIO_H
#define MEASUREMENT_GPIO_H

#include <stdbool.h>

enum measurement_channel {
    MEASUREMENT_INIT,
    MEASUREMENT_SENSOR,
    MEASUREMENT_CRYPTO,
    MEASUREMENT_BLE_SUBMIT,
    MEASUREMENT_ADVERTISING,
    MEASUREMENT_CONNECTED,
#ifdef CONFIG_WEARABLE_MEASUREMENT_SENSOR_DETAIL
    MEASUREMENT_SENSOR_BUS,
    MEASUREMENT_SENSOR_ESTIMATE,
#endif
    MEASUREMENT_CHANNEL_COUNT
};

enum measurement_crypto_operation {
    MEASUREMENT_CRYPTO_PIPELINE,
    MEASUREMENT_CRYPTO_KEM,
    MEASUREMENT_CRYPTO_HKDF,
    MEASUREMENT_CRYPTO_AEAD,
    MEASUREMENT_CRYPTO_SIGN,
    MEASUREMENT_CRYPTO_NVS,
    MEASUREMENT_CRYPTO_KEM_KEYGEN,
    MEASUREMENT_CRYPTO_KEM_IMPORT,
    MEASUREMENT_CRYPTO_DSA_INIT,
    MEASUREMENT_CRYPTO_DSA_KEYGEN,
    MEASUREMENT_CRYPTO_RNG_INIT,
    MEASUREMENT_CRYPTO_PREPARE,
    MEASUREMENT_CRYPTO_ENTROPY,
    MEASUREMENT_CRYPTO_KEM_MATRIX,
};

#ifdef CONFIG_WEARABLE_MEASUREMENT
int measurement_gpio_init(void);
void measurement_gpio_set(enum measurement_channel channel, bool active);
#else
static inline void measurement_gpio_set(enum measurement_channel channel, bool active)
{
    (void)channel;
    (void)active;
}
#endif

static inline void measurement_crypto_set(enum measurement_crypto_operation operation,
                                          bool active)
{
#ifdef CONFIG_WEARABLE_MEASUREMENT
    if (CONFIG_WEARABLE_CRYPTO_GATE == operation) {
        measurement_gpio_set(MEASUREMENT_CRYPTO, active);
    }
#else
    (void)operation;
    (void)active;
#endif
}

#endif
