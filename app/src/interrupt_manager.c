#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(interrupt_manager, LOG_LEVEL_INF);

#define SW0_NODE DT_ALIAS(sw0)

static const struct gpio_dt_spec button =
    GPIO_DT_SPEC_GET(SW0_NODE, gpios);

static struct gpio_callback button_cb_data;

static void button_pressed_callback(
    const struct device *dev,
    struct gpio_callback *cb,
    uint32_t pins)
{
    LOG_INF("Button interrupt detected!");
}

int interrupt_manager_init(void)
{
    int ret;

    if (!device_is_ready(button.port))
    {
        LOG_ERR("Button device not ready");
        return -ENODEV;
    }

    ret = gpio_pin_configure_dt(&button, GPIO_INPUT);
    if (ret < 0)
    {
        LOG_ERR("Failed to configure button");
        return ret;
    }

    ret = gpio_pin_interrupt_configure_dt(
        &button,
        GPIO_INT_EDGE_TO_ACTIVE);
    if (ret < 0)
    {
        LOG_ERR("Failed to configure interrupt");
        return ret;
    }

    gpio_init_callback(
        &button_cb_data,
        button_pressed_callback,
        BIT(button.pin));

    gpio_add_callback(
        button.port,
        &button_cb_data);

    LOG_INF("Interrupt manager initialized");

    return 0;
}