#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

#include "interrupt_manager.h"
#include "gpio_manager.h"
#include "max30102.h"

LOG_MODULE_REGISTER(interrupt_manager, LOG_LEVEL_INF);

/* ─── Semaphore ──────────────────────────── */
/* Initial count = 0 (no data yet)           */
/* Max count = 1 (one pending read at a time)*/
static K_SEM_DEFINE(max30102_data_sem, 0, 1);

/* ─── Interrupt Callback ─────────────────── */
static void max30102_int_callback(
    const struct device *dev,
    struct gpio_callback *cb,
    uint32_t pins)
{
    /* Step 1 — clear interrupt on MAX30102   */
    /* this reads status register             */
    /* sets data_ready_flag inside max30102.c */
    max30102_clear_interrupt();

    /* Step 2 — wake up sensor task */
    k_sem_give(&max30102_data_sem);
}

/* ─── Init ───────────────────────────────── */
int interrupt_manager_init(void)
{
    LOG_INF("Initializing Interrupt Manager...");

    /* Register our callback with gpio_manager */
    gpio_manager_register_max30102_callback(
        max30102_int_callback);

    /* Enable the interrupt pin */
    gpio_manager_enable_max30102_int();

    LOG_INF("MAX30102 interrupt configured");

    return 0;
}

/* ─── Semaphore Access ───────────────────── */
struct k_sem *interrupt_manager_get_sem(void)
{
    return &max30102_data_sem;
}