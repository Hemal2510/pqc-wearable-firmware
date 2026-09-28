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
#include "nvs_manager.h"
#include "ntt_accelerator.h"


LOG_MODULE_REGISTER(main_module, LOG_LEVEL_INF);

int main(void)
{
    int ret;

    LOG_INF("=================================");
    LOG_INF("PQC Wearable Firmware Booting");
    LOG_INF("=================================");

    /* ── Hardware Layer ── */
    gpio_manager_init();
    gpio_led_on();

    uart_manager_init();

    ret = i2c_manager_init();
    if (ret < 0)
    {
        LOG_ERR("I2C init failed (%d)", ret);
    }

    ret = spi_manager_init();
    if (ret < 0)
    {
        LOG_ERR("SPI init failed (%d)", ret);
    }

    /* ── Storage Layer ── */
    ret = nvs_manager_init();
    if (ret < 0)
    {
        LOG_ERR("NVS init failed (%d)", ret);
        return -1;
    }

    /* ── Sensor Layer ── */
    ret = sensor_manager_init();
    if (ret < 0)
    {
        LOG_WRN("Sensor init failed (%d) — continuing", ret);
    }

    /* ── FPGA Accelerator ── */
    ret = ntt_accelerator_init();
    if (ret < 0)
    {
        LOG_WRN("NTT accelerator init failed (%d) — continuing", ret);
    }

    /* ── Crypto Layer ── */
    ret = crypto_manager_init();
    if (ret < 0)
    {
        LOG_ERR("Crypto init failed (%d)", ret);
        return -1;
    }

    /* ── Transport Layer ── 
    ret = dtls_transport_init();
    if (ret < 0)
    {
        LOG_ERR("DTLS transport init failed (%d)", ret);
        return -1;
    } */

    /* ── Interrupt Layer ── */
    interrupt_manager_init();
    timer_manager_init();

    /* ── BLE Layer ── */
    /*
    ret = ble_manager_init();
    if (ret < 0)
    {
        LOG_ERR("BLE init failed (%d)", ret);
        return -1;
    }*/

    gpio_led_off();

    LOG_INF("=================================");
    LOG_INF("System Initialization Complete");
    LOG_INF("=================================");

    /* ── Start RTOS Threads ── */
    start_tasks();

    /* Main thread sleeps forever */
    while (1)
    {
        k_sleep(K_SECONDS(10));
    }

    return 0;
}