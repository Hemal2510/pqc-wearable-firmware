#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "tasks.h"
#include "gpio_manager.h"
#include "spi_manager.h"
#include "uart_manager.h"
#include "i2c_manager.h"
#include "interrupt_manager.h"
#include "timer_manager.h"

LOG_MODULE_REGISTER(main_module, LOG_LEVEL_INF);

int main(void)
{
    LOG_INF("PQC Wearable Firmware Booting");

    gpio_manager_init();
    uart_manager_init();
    spi_manager_init();

    i2c_manager_init();
    i2c_scan_bus();

    start_tasks();

    interrupt_manager_init();

    timer_manager_init();

    return 0;
}