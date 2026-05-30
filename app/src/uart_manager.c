#include <zephyr/logging/log.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>

#include "uart_manager.h"

LOG_MODULE_REGISTER(uart_manager, LOG_LEVEL_INF);

static const struct device *uart_dev;

void uart_manager_init(void)
{
    uart_dev = DEVICE_DT_GET(
                    DT_CHOSEN(zephyr_console));

    if (!device_is_ready(uart_dev))
    {
        LOG_ERR("UART device not ready");
        return;
    }

    LOG_INF("UART Manager Initialized");
}

void uart_send_char(char c)
{
    uart_poll_out(uart_dev, c);
}

void uart_send_string(const char *str)
{
    while (*str)
    {
        uart_send_char(*str);
        str++;
    }
}