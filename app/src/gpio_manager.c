#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>

#include "gpio_manager.h"

LOG_MODULE_REGISTER(gpio_manager, LOG_LEVEL_INF);

static const struct gpio_dt_spec led =
    GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

void gpio_manager_init(void)
{
    int ret;

    ret = gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);

    if (ret < 0)
    {
        LOG_ERR("Failed to configure LED GPIO");
        return;
    }

    LOG_INF("GPIO Manager Initialized");
}

void gpio_led_on(void)
{
    gpio_pin_set_dt(&led, 1);
}

void gpio_led_off(void)
{
    gpio_pin_set_dt(&led, 0);
}

void gpio_led_toggle(void)
{
    gpio_pin_toggle_dt(&led);
}