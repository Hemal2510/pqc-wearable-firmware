#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/util.h>

#include "measurement_gpio.h"

static const struct device *const port = DEVICE_DT_GET(DT_NODELABEL(gpio0));
static const gpio_pin_t pins[] = {4, 5, 6, 7};

BUILD_ASSERT(ARRAY_SIZE(pins) == MEASUREMENT_CHANNEL_COUNT);

int measurement_gpio_init(void)
{
    if (!device_is_ready(port)) {
        return -ENODEV;
    }

    for (size_t i = 0; i < ARRAY_SIZE(pins); ++i) {
        int ret = gpio_pin_configure(port, pins[i], GPIO_OUTPUT_INACTIVE);
        if (ret < 0) {
            return ret;
        }
    }
    return 0;
}

void measurement_gpio_set(enum measurement_channel channel, bool active)
{
    gpio_pin_set_raw(port, pins[channel], active);
}
