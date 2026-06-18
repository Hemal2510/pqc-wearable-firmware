#ifndef GPIO_MANAGER_H
#define GPIO_MANAGER_H

#include <zephyr/drivers/gpio.h>

/* ─── LED Functions ──────────────────────── */
void gpio_manager_init(void);
void gpio_led_on(void);
void gpio_led_off(void);
void gpio_led_toggle(void);

/* ─── MAX30102 Interrupt Functions ──────── */
void gpio_manager_register_max30102_callback(
    gpio_callback_handler_t handler);
void gpio_manager_enable_max30102_int(void);
void gpio_manager_disable_max30102_int(void);

/* ─── FPGA DONE Interrupt Functions ─────── */
void gpio_manager_register_fpga_callback(
    gpio_callback_handler_t handler);
void gpio_manager_enable_fpga_int(void);
void gpio_manager_disable_fpga_int(void);

#endif