#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "tasks.h"
#include "measurement_gpio.h"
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

/*
 * SENSOR_BRINGUP: 1 = only I2C scan + live HR/SpO2 on the console
 *                     (BLE, crypto, SPI, NVS never start)
 *                 0 = normal firmware
 */
#define SENSOR_BRINGUP 0

#if SENSOR_BRINGUP
static void sensor_bringup(void)
{
    LOG_INF("*** SENSOR BRING-UP MODE ***");
    LOG_INF("Expect: SDA=P1.02  SCL=P1.03 (arduino_i2c)");

    if (i2c_manager_init() < 0)
    {
        LOG_ERR("I2C bus not ready - check overlay / pin conflicts");
        while (1)
        {
            k_sleep(K_SECONDS(10));
        }
    }

    /* Retry until the sensor answers, so wires can be re-seated without reflashing */
    while (1)
    {
        i2c_scan_bus();

        if (sensor_manager_init() == 0)
        {
            break;
        }

        LOG_WRN("Sensor not responding - retrying in 3 s");
        k_sleep(K_SECONDS(3));
    }

    LOG_INF("Streaming. Rest a fingertip lightly on the sensor and keep still.");

    int64_t last_print = 0;

    while (1)
    {
        sensor_data_t d = sensor_manager_read();
        int64_t now = k_uptime_get();

        if (now - last_print >= 1000)
        {
            sensor_debug_t g;

            last_print = now;
            sensor_manager_get_debug(&g);

            if (!g.finger)
            {
                LOG_INF("No finger (IR=%lu)", (unsigned long)d.raw_ir);
            }
            else if (g.warmup_pct < 100)
            {
                LOG_INF("Warming up... %u%%  (IR=%lu)",
                        (unsigned)g.warmup_pct, (unsigned long)d.raw_ir);
            }
            else if (!d.valid)
            {
                LOG_INF("Weak or moving signal, keep still  (Q=%d IR=%lu)",
                        g.quality_x100, (unsigned long)d.raw_ir);
            }
            else
            {
                LOG_INF("HR=%d BPM  SpO2=%d%%  | R=%d.%02d PI=%d.%02d%% Q=%d fs=%d.%d Hz IR=%lu RED=%lu",
                        d.heart_rate, d.spo2,
                        g.r_x100 / 100, g.r_x100 % 100,
                        g.pi_x100 / 100, g.pi_x100 % 100,
                        g.quality_x100,
                        g.fs_x10 / 10, g.fs_x10 % 10,
                        (unsigned long)d.raw_ir, (unsigned long)d.raw_red);
            }
        }

        k_msleep(20);
    }
}
#endif /* SENSOR_BRINGUP */

int main(void)
{
    int ret;

#ifdef CONFIG_WEARABLE_MEASUREMENT
    ret = measurement_gpio_init();
    if (ret < 0) {
        return ret;
    }
    measurement_gpio_set(MEASUREMENT_INIT, true);
#endif

    LOG_INF("=================================");
    LOG_INF("PQC Wearable Firmware Booting");
    LOG_INF("=================================");

    /* -- Hardware Layer -- */
    gpio_manager_init();
    gpio_led_on();

#if SENSOR_BRINGUP
    sensor_bringup();   /* never returns */
#endif

    uart_manager_init();

    ret = i2c_manager_init();
    if (ret < 0)
    {
        LOG_ERR("I2C init failed (%d)", ret);
    }

#ifdef CONFIG_WEARABLE_FPGA_BRINGUP
    ret = spi_manager_init();
    if (ret < 0)
    {
        LOG_ERR("SPI init failed (%d)", ret);
    }
#endif

    /* -- Storage Layer -- */
    ret = nvs_manager_init();
    if (ret < 0)
    {
        LOG_ERR("NVS init failed (%d)", ret);
        return -1;
    }

    /* -- Sensor Layer -- */
    ret = sensor_manager_init();
    if (ret < 0)
    {
        LOG_WRN("Sensor init failed (%d) - continuing", ret);
    }

#ifdef CONFIG_WEARABLE_FPGA_BRINGUP
    /* -- FPGA Accelerator -- */
    ret = ntt_accelerator_init();
    if (ret < 0)
    {
        LOG_WRN("NTT accelerator init failed (%d) - continuing", ret);
    }
#endif

    /* -- Crypto Layer -- */
    ret = crypto_manager_init();
    if (ret < 0)
    {
        LOG_ERR("Crypto init failed (%d)", ret);
        return -1;
    }

    /* -- Interrupt Layer -- */
    interrupt_manager_init();
    timer_manager_init();

    /* -- BLE Layer -- */
    ret = ble_manager_init();
    if (ret < 0)
    {
        LOG_ERR("BLE init failed (%d)", ret);
        return -1;
    }

    gpio_led_off();

    LOG_INF("=================================");
    LOG_INF("System Initialization Complete");
    LOG_INF("=================================");

    measurement_gpio_set(MEASUREMENT_INIT, false);

    /* -- Start RTOS Threads -- */
    start_tasks();

    /* Main thread sleeps forever */
    while (1)
    {
        k_sleep(K_SECONDS(10));
    }

    return 0;
}