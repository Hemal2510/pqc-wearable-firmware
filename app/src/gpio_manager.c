#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>

#include "gpio_manager.h"

LOG_MODULE_REGISTER(gpio_manager, LOG_LEVEL_INF);

/* ─── LED pin from devicetree ────────────── */
static const struct gpio_dt_spec led =
    GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

/* ─── MAX30102 INT pin — direct GPIO ─────── */
/* P0.28 — change pin number when real hardware arrives */
#define MAX30102_INT_PORT DEVICE_DT_GET(DT_NODELABEL(gpio0))
#define MAX30102_INT_PIN  28
#define MAX30102_INT_FLAGS (GPIO_INPUT | GPIO_PULL_UP | GPIO_ACTIVE_LOW)

static const struct device *max30102_int_port;
static struct gpio_callback max30102_cb_data;

/* ─── Init ───────────────────────────────── */
void gpio_manager_init(void)
{
    int ret;

    /* ── LED setup ── */
    if (!gpio_is_ready_dt(&led))
    {
        LOG_ERR("LED GPIO not ready");
        return;
    }

    ret = gpio_pin_configure_dt(&led,
                                GPIO_OUTPUT_INACTIVE);
    if (ret < 0)
    {
        LOG_ERR("Failed to configure LED GPIO");
        return;
    }

    /* ── MAX30102 INT pin setup ── */
    max30102_int_port = DEVICE_DT_GET(DT_NODELABEL(gpio0));

    if (!device_is_ready(max30102_int_port))
    {
        LOG_ERR("MAX30102 INT GPIO port not ready");
        return;
    }

    ret = gpio_pin_configure(max30102_int_port,
                             MAX30102_INT_PIN,
                             MAX30102_INT_FLAGS);
    if (ret < 0)
    {
        LOG_ERR("Failed to configure MAX30102 INT pin");
        return;
    }

    LOG_INF("GPIO Manager Initialized");
}

/* ─── MAX30102 Interrupt ─────────────────── */
void gpio_manager_register_max30102_callback(
    gpio_callback_handler_t handler)
{
    gpio_init_callback(&max30102_cb_data,
                       handler,
                       BIT(MAX30102_INT_PIN));

    gpio_add_callback(max30102_int_port,
                      &max30102_cb_data);

    LOG_INF("MAX30102 interrupt callback registered");
}

void gpio_manager_enable_max30102_int(void)
{
    gpio_pin_interrupt_configure(
        max30102_int_port,
        MAX30102_INT_PIN,
        GPIO_INT_EDGE_FALLING);

    LOG_INF("MAX30102 interrupt enabled");
}

void gpio_manager_disable_max30102_int(void)
{
    gpio_pin_interrupt_configure(
        max30102_int_port,
        MAX30102_INT_PIN,
        GPIO_INT_DISABLE);

    LOG_INF("MAX30102 interrupt disabled");
}

/* ─── LED ────────────────────────────────── */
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