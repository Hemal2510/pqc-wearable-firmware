#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

#include "interrupt_manager.h"
#include "gpio_manager.h"
#include "max30102.h"

LOG_MODULE_REGISTER(interrupt_manager, LOG_LEVEL_INF);

/* ─── Semaphores ─────────────────────────── */
static K_SEM_DEFINE(max30102_data_sem, 0, 1);
static K_SEM_DEFINE(fpga_done_sem,     0, 1);

/* ─── MAX30102 Callback ───────────────────── */
static void max30102_int_callback(
    const struct device *dev,
    struct gpio_callback *cb,
    uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);
    k_sem_give(&max30102_data_sem);
}

/* ─── FPGA DONE Callback ─────────────────── */
static void fpga_done_callback(
    const struct device *dev,
    struct gpio_callback *cb,
    uint32_t pins)
{
    k_sem_give(&fpga_done_sem);
}

/* ─── Init ───────────────────────────────── */
int interrupt_manager_init(void)
{
    LOG_INF("Initializing Interrupt Manager...");

    /* ── MAX30102 ── */
    if (IS_ENABLED(CONFIG_WEARABLE_SENSOR_IRQ)) {
        gpio_manager_register_max30102_callback(max30102_int_callback);
        gpio_manager_enable_max30102_int();
    }

    LOG_INF("MAX30102 interrupt configured");

    /* ── FPGA DONE ── */
    return 0;
}

/* ─── Semaphore Access ───────────────────── */
struct k_sem *interrupt_manager_get_sem(void)
{
    return &max30102_data_sem;
}

void interrupt_manager_enable_fpga_done(void)
{
    static bool enabled;

    if (!enabled) {
        gpio_manager_register_fpga_callback(fpga_done_callback);
        gpio_manager_enable_fpga_int();
        enabled = true;
    }
}

struct k_sem *interrupt_manager_get_fpga_sem(void)
{
    return &fpga_done_sem;
}