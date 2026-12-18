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
    MEASUREMENT_CHANNEL_COUNT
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

#endif
