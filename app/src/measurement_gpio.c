#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/util.h>

#include "measurement_gpio.h"

static const struct gpio_dt_spec pins[] = {
    {DEVICE_DT_GET(DT_NODELABEL(gpio0)), 4, GPIO_ACTIVE_HIGH},
    {DEVICE_DT_GET(DT_NODELABEL(gpio0)), 5, GPIO_ACTIVE_HIGH},
    {DEVICE_DT_GET(DT_NODELABEL(gpio0)), 6, GPIO_ACTIVE_HIGH},
    {DEVICE_DT_GET(DT_NODELABEL(gpio0)), 7, GPIO_ACTIVE_HIGH},
    {DEVICE_DT_GET(DT_NODELABEL(gpio1)), 4, GPIO_ACTIVE_HIGH},
    {DEVICE_DT_GET(DT_NODELABEL(gpio1)), 5, GPIO_ACTIVE_HIGH},
#ifdef CONFIG_WEARABLE_MEASUREMENT_SENSOR_DETAIL
    {DEVICE_DT_GET(DT_NODELABEL(gpio1)), 6, GPIO_ACTIVE_HIGH},
    {DEVICE_DT_GET(DT_NODELABEL(gpio1)), 7, GPIO_ACTIVE_HIGH},
#endif
};

BUILD_ASSERT(ARRAY_SIZE(pins) == MEASUREMENT_CHANNEL_COUNT);

int measurement_gpio_init(void)
{
    for (size_t i = 0; i < ARRAY_SIZE(pins); ++i) {
        if (!gpio_is_ready_dt(&pins[i])) {
            return -ENODEV;
        }
        int ret = gpio_pin_configure_dt(&pins[i], GPIO_OUTPUT_INACTIVE);
        if (ret < 0) {
            return ret;
        }
    }
    return 0;
}

void measurement_gpio_set(enum measurement_channel channel, bool active)
{
    gpio_pin_set_dt(&pins[channel], active);
}
