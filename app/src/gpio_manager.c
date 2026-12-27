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
#define MAX30102_INT_PIN  28
#define MAX30102_INT_FLAGS (GPIO_INPUT | GPIO_PULL_UP | GPIO_ACTIVE_LOW)

/* ─── FPGA DONE pin — direct GPIO ───────── */
/* P0.29 — change when real hardware arrives */
#define FPGA_DONE_PIN DT_GPIO_PIN(DT_PATH(zephyr_user), fpga_done_gpios)
#define FPGA_DONE_FLAGS (GPIO_INPUT | DT_GPIO_FLAGS(DT_PATH(zephyr_user), fpga_done_gpios))

static const struct device *gpio0_port;
static struct gpio_callback max30102_cb_data;
static struct gpio_callback fpga_done_cb_data;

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

    if (IS_ENABLED(CONFIG_WEARABLE_STATUS_LEDS) ||
        IS_ENABLED(CONFIG_WEARABLE_FPGA_BENCH)) {
        ret = gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);
        if (ret < 0) {
            LOG_ERR("Failed to configure LED GPIO");
            return;
        }
    }

    /* ── Get GPIO0 port ── */
    gpio0_port = DEVICE_DT_GET(DT_NODELABEL(gpio0));

    if (!device_is_ready(gpio0_port))
    {
        LOG_ERR("GPIO0 port not ready");
        return;
    }

    /* ── MAX30102 INT pin setup ── */
    if (IS_ENABLED(CONFIG_WEARABLE_SENSOR_IRQ)) {
        ret = gpio_pin_configure(gpio0_port, MAX30102_INT_PIN, MAX30102_INT_FLAGS);
        if (ret < 0) {
            LOG_ERR("Failed to configure MAX30102 INT pin");
        }
    }

    /* ── FPGA DONE pin setup ── */
#ifdef CONFIG_WEARABLE_FPGA_DONE_IRQ
    ret = gpio_pin_configure(gpio0_port,
                             FPGA_DONE_PIN,
                             FPGA_DONE_FLAGS);
    if (ret < 0)
    {
        LOG_ERR("Failed to configure FPGA DONE pin");
        return;
    }

#endif
    LOG_INF("GPIO Manager Initialized");
}

/* ─── MAX30102 Interrupt ─────────────────── */
void gpio_manager_register_max30102_callback(
    gpio_callback_handler_t handler)
{
    gpio_init_callback(&max30102_cb_data,
                       handler,
                       BIT(MAX30102_INT_PIN));

    gpio_add_callback(gpio0_port,
                      &max30102_cb_data);

    LOG_INF("MAX30102 interrupt callback registered");
}

void gpio_manager_enable_max30102_int(void)
{
    gpio_pin_interrupt_configure(
        gpio0_port,
        MAX30102_INT_PIN,
        GPIO_INT_EDGE_FALLING);

    LOG_INF("MAX30102 interrupt enabled");
}

void gpio_manager_disable_max30102_int(void)
{
    gpio_pin_interrupt_configure(
        gpio0_port,
        MAX30102_INT_PIN,
        GPIO_INT_DISABLE);

    LOG_INF("MAX30102 interrupt disabled");
}

/* ─── FPGA DONE Interrupt ────────────────── */
void gpio_manager_register_fpga_callback(
    gpio_callback_handler_t handler)
{
    gpio_init_callback(&fpga_done_cb_data,
                       handler,
                       BIT(FPGA_DONE_PIN));

    gpio_add_callback(gpio0_port,
                      &fpga_done_cb_data);

    LOG_INF("FPGA DONE callback registered");
}

void gpio_manager_enable_fpga_int(void)
{
    gpio_pin_interrupt_configure(
        gpio0_port,
        FPGA_DONE_PIN,
        GPIO_INT_EDGE_RISING);

    LOG_INF("FPGA DONE interrupt enabled");
}

void gpio_manager_disable_fpga_int(void)
{
    gpio_pin_interrupt_configure(
        gpio0_port,
        FPGA_DONE_PIN,
        GPIO_INT_DISABLE);

    LOG_INF("FPGA DONE interrupt disabled");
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