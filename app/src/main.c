#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "tasks.h"
#include "gpio_manager.h"
#include "spi_manager.h"
#include "uart_manager.h"
#include "i2c_manager.h"
#include "interrupt_manager.h"
#include "timer_manager.h"
#include "ble_manager.h"
#include "sensor_manager.h"
#include "crypto_manager.h"
#include "max30102.h"
#include "nvs_manager.h"
LOG_MODULE_REGISTER(main_module, LOG_LEVEL_INF);

int main(void)
{
    int err;

    LOG_INF("=================================");
    LOG_INF("PQC Wearable Firmware Booting");
    LOG_INF("=================================");

    /* Hardware Initialization */
    gpio_manager_init();

    uart_manager_init();

    spi_manager_init();

    i2c_manager_init();
    i2c_scan_bus();

    sensor_manager_init();

    crypto_manager_init();

    interrupt_manager_init();

    timer_manager_init();

    

    /* BLE Initialization */
    err = ble_manager_init();

    if (err)
    {
        LOG_ERR("BLE Manager initialization failed");
        return -1;
    }

    /* Start RTOS Threads */
    start_tasks();

    LOG_INF("System Initialization Complete");

    while (1)
    {
        k_sleep(K_SECONDS(1));
    }

    return 0;
}