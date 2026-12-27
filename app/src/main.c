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
#include "max30102.h"
#include "crypto_manager.h"
#include "nvs_manager.h"
#include "ntt_accelerator.h"
#include "fpga_mlkem_hook.h"
#include "fpga_bridge.h"
#include "fpga_timing.h"

LOG_MODULE_REGISTER(main_module, LOG_LEVEL_INF);

/*
 * SENSOR_BRINGUP:
 *   0 = normal firmware
 *   1 = live HR/SpO2 on the console (no BLE / crypto)
 *   2 = raw capture: sweeps the LED current while you keep ONE finger still and
 *       prints  n,t_ms,led_code,red,ir  lines (save them with capture.ps1)
 */
#define SENSOR_BRINGUP 0

/*
 * FPGA_BRINGUP: 1 = SPI + NTT tests against the OrangeCrab on the console
 *                   (nothing else runs: no BLE, no crypto, no sensor)
 *               0 = normal firmware
 */
#define FPGA_BRINGUP IS_ENABLED(CONFIG_WEARABLE_FPGA_BENCH)

#ifdef CONFIG_WEARABLE_MLKEM_CACHE_BENCH
void mlkem_cache_bench(void);
#endif

#if SENSOR_BRINGUP
static void sensor_bringup_init(void)
{
    LOG_INF("*** SENSOR BRING-UP MODE %d ***", SENSOR_BRINGUP);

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
}
#endif

#if SENSOR_BRINGUP == 1
static void sensor_bringup(void)
{
    sensor_bringup_init();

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
                LOG_INF("Weak/moving: Q=%d PI=%d.%02d%% R=%d.%02d IR=%lu",
                        g.quality_x100,
                        g.pi_x100 / 100, g.pi_x100 % 100,
                        g.r_x100 / 100, g.r_x100 % 100,
                        (unsigned long)d.raw_ir);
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
#endif /* SENSOR_BRINGUP == 1 */

#if SENSOR_BRINGUP == 2
static void sensor_bringup(void)
{
    /* LED current codes: 0.2 mA per step -> 3.0, 6.2, 9.4, 12.6, 15.8 mA */
    static const uint8_t steps[] = {0x0F, 0x1F, 0x2F, 0x3F, 0x4F};
    const int64_t step_ms = 20000;
    uint32_t red = 0, ir = 0, n = 0;

    sensor_bringup_init();

    for (int i = 8; i > 0; i--)
    {
        printk("# place finger now and keep still, starting in %d s\n", i);
        k_sleep(K_SECONDS(1));
    }

    printk("# CAPTURE START\n");
    printk("n,t_ms,led_code,red,ir\n");

    for (size_t s = 0; s < ARRAY_SIZE(steps); s++)
    {
        i2c_manager_write_reg(MAX30102_I2C_ADDR, MAX30102_REG_LED1_PA, steps[s]);
        i2c_manager_write_reg(MAX30102_I2C_ADDR, MAX30102_REG_LED2_PA, steps[s]);
        printk("# LED code 0x%02X\n", (unsigned)steps[s]);

        int64_t end = k_uptime_get() + step_ms;

        while (k_uptime_get() < end)
        {
            while (max30102_read_fifo(&red, &ir) == 0)
            {
                printk("%u,%u,%u,%u,%u\n",
                       (unsigned)n++, (unsigned)k_uptime_get(),
                       (unsigned)steps[s], (unsigned)red, (unsigned)ir);
            }

            k_msleep(20);
        }
    }

    printk("# CAPTURE DONE\n");

    while (1)
    {
        k_sleep(K_SECONDS(10));
    }
}
#endif /* SENSOR_BRINGUP == 2 */

static int select_configured_fpga_rate(void)
{
    uint32_t rate = CONFIG_WEARABLE_FPGA_SPI_KHZ * 1000u;

    if (rate == 250000) {
        return 0;
    }
    int ret = fpga_bridge_set_frequency(rate);
    if (!ret) {
        ret = ntt_accelerator_init();
    }
    if (ret) {
        LOG_ERR("FPGA requested SPI rate %u Hz unavailable (%d)", rate, ret);
    }
    return ret;
}

#if FPGA_BRINGUP
void fpga_clock_sweep(void);
void mlkem_fpga_test_start(void);

static void fpga_bringup(void)
{
    int ret = spi_manager_init();

    if (!ret) {
        ret = ntt_accelerator_init();
    }
    if (ret) {
        LOG_ERR("FPGA diagnostics unavailable (%d)", ret);
    } else {
        if (IS_ENABLED(CONFIG_WEARABLE_FPGA_RATE_SWEEP)) {
            fpga_clock_sweep();
        }
        if (!select_configured_fpga_rate()) {
            mlkem_fpga_test_start();
        }
    }
    while (1) {
        k_sleep(K_FOREVER);
    }
}
#endif

int main(void)
{
    int ret;

    if ((FPGA_BRINGUP || IS_ENABLED(CONFIG_WEARABLE_MLKEM_CACHE_BENCH) ||
         (IS_ENABLED(CONFIG_WEARABLE_FPGA_OFFLOAD) &&
          !IS_ENABLED(CONFIG_WEARABLE_FPGA_FULL_ENCAP)) ||
         IS_ENABLED(CONFIG_WEARABLE_KEM_DIAGNOSTICS)) && fpga_timing_init()) {
        LOG_WRN("FPGA TIMER2 unavailable; using the Zephyr system counter");
    }

#ifdef CONFIG_WEARABLE_MLKEM_CACHE_BENCH
    if (IS_ENABLED(CONFIG_WEARABLE_FPGA_MATRIX_BENCH)) {
        ret = spi_manager_init();
        if (!ret) {
            ret = ntt_accelerator_init();
        }
        if (!ret) {
            ret = select_configured_fpga_rate();
        }
        if (ret) {
            LOG_ERR("Matrix FPGA unavailable (%d)", ret);
            return ret;
        }
    }
    mlkem_cache_bench();
    return 0;
#endif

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
    if (IS_ENABLED(CONFIG_WEARABLE_STATUS_LEDS)) {
        gpio_led_on();
    }

#if FPGA_BRINGUP
    fpga_bringup();   /* never returns */
#endif

#if SENSOR_BRINGUP
    sensor_bringup();   /* never returns */
#endif

#ifdef CONFIG_SERIAL
    uart_manager_init();
#endif

    bool sensor_ready = false;
    if (IS_ENABLED(CONFIG_WEARABLE_FULL) || IS_ENABLED(CONFIG_WEARABLE_SENSOR_ONLY)) {
        ret = i2c_manager_init();
        if (ret == 0) {
            ret = sensor_manager_init();
        }
        if (ret == 0) {
            sensor_ready = true;
            interrupt_manager_init();
        } else {
            LOG_ERR("Sensor initialization failed (%d)", ret);
            if (IS_ENABLED(CONFIG_WEARABLE_SENSOR_ONLY)) {
                return ret;
            }
        }
    }

    if (IS_ENABLED(CONFIG_WEARABLE_FULL)) {
        /* -- Storage Layer -- */
        ret = nvs_manager_init();
        if (ret < 0)
        {
            LOG_ERR("NVS init failed (%d)", ret);
            return -1;
        }

        /* -- FPGA Accelerator -- */
        if (IS_ENABLED(CONFIG_WEARABLE_FPGA_OFFLOAD)) {
            ret = spi_manager_init();
            if (!ret) {
                ret = ntt_accelerator_init();
            }
            if (!ret) {
                ret = select_configured_fpga_rate();
            }
            if (ret == 0) {
                fpga_mlkem_set_enabled(1);
            } else {
                LOG_WRN("FPGA accelerator unavailable (%d), using wolfSSL software", ret);
            }
        }

        /* -- Crypto Layer -- */
        ret = crypto_manager_init();
        if (ret < 0)
        {
            LOG_ERR("Crypto init failed (%d)", ret);
            return -1;
        }
    }
    if (IS_ENABLED(CONFIG_WEARABLE_DEBUG_WAKEUPS)) {
        timer_manager_init();
    }

    /* -- BLE Layer -- */
    if (IS_ENABLED(CONFIG_WEARABLE_FULL) || IS_ENABLED(CONFIG_WEARABLE_BLE_ONLY)) {
        ret = ble_manager_init();
        if (ret < 0)
        {
            LOG_ERR("BLE init failed (%d)", ret);
            return -1;
        }
    }

    if (IS_ENABLED(CONFIG_WEARABLE_STATUS_LEDS)) {
        gpio_led_off();
    }

    LOG_INF("=================================");
    LOG_INF("System Initialization Complete");
    LOG_INF("=================================");

    measurement_gpio_set(MEASUREMENT_INIT, false);

    /* -- Start RTOS Threads -- */
    if (IS_ENABLED(CONFIG_WEARABLE_FULL) || IS_ENABLED(CONFIG_WEARABLE_SENSOR_ONLY)) {
        start_tasks(sensor_ready);
    }

    /* Keep the old diagnostic cadence only when requested. */
    while (IS_ENABLED(CONFIG_WEARABLE_DEBUG_WAKEUPS))
    {
        k_sleep(K_SECONDS(10));
    }

    return 0;
}
