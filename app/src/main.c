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
#include "max30102.h"
#include "crypto_manager.h"
#include "nvs_manager.h"
#include "ntt_accelerator.h"
#include "fpga_bridge.h"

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
#define FPGA_BRINGUP 1

#define FPGA_SWEEP 1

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

#if FPGA_BRINGUP
static uint16_t tp_in[NTT_N];
static uint16_t tp_hw[NTT_N];
static uint16_t tp_sw[NTT_N];

static void make_poly(uint16_t *p, uint32_t seed)
{
    for (int i = 0; i < NTT_N; i++)
    {
        seed = seed * 1664525u + 1013904223u;
        p[i] = (uint16_t)((seed >> 8) % NTT_Q);
    }
}

static int count_mismatch(const uint16_t *got, const uint16_t *want, const char *tag)
{
    int bad = 0;

    for (int i = 0; i < NTT_N; i++)
    {
        if (got[i] != want[i])
        {
            if (bad < 4)
            {
                LOG_ERR("  %s[%d]: got %u, expected %u", tag, i,
                        (unsigned)got[i], (unsigned)want[i]);
            }
            bad++;
        }
    }

    return bad;
}

static uint32_t us_since(uint32_t c0)
{
    return k_cyc_to_us_floor32(k_cycle_get_32() - c0);
}

#define MS_INT(us)  ((unsigned)((us) / 1000))
#define MS_FRAC(us) ((unsigned)(((us) % 1000) / 100))

#if FPGA_SWEEP
void fpga_clock_sweep(void);   /* app/src/fpga_clock_sweep.c */
#endif

static void fpga_bringup(void)
{
    int fails = 0;
    uint32_t c0;

    LOG_INF("*** FPGA BRING-UP MODE ***");
   LOG_INF("Wiring: SCK=P1.15  MOSI=P1.13  MISO=P1.14  CS=P1.12  + common GND");
    if (spi_manager_init() < 0)
    {
        LOG_ERR("SPI init failed");
        while (1)
        {
            k_sleep(K_SECONDS(10));
        }
    }

    /* ---- T1: can we talk to the FPGA at all? ---- */
    uint8_t st[3] = {0xFF, 0xFF, 0xFF};

    for (int i = 0; i < 3; i++)
    {
        if (fpga_read_status(&st[i]) < 0)
        {
            st[i] = 0xFF;
        }
    }

    bool t1 = !(st[0] == 0xFF && st[1] == 0xFF && st[2] == 0xFF) &&
              st[0] == st[1] && st[1] == st[2];

    LOG_INF("[T1] status x3: %02X %02X %02X  -> %s",
            st[0], st[1], st[2], t1 ? "OK" : "FAIL");

    if (!t1)
    {
        fails++;
        LOG_ERR("  FF FF FF = MISO stuck high: check MISO wire, FPGA power, bitstream, common GND");
    }

    /* ---- T2: single coefficients ---- */
    static const uint16_t pat[8] = {0x0000, 0x0FFF, 0x0555, 0x0AAA,
                                    0x0123, 0x0ABC, 0x0801, 0x0D00};
    static const uint8_t  adr[8] = {0, 1, 2, 100, 127, 128, 200, 255};
    int bad2 = 0;

    for (int i = 0; i < 8; i++)
    {
        fpga_write_coeff(adr[i], pat[i]);
    }

    for (int i = 0; i < 8; i++)
    {
        uint16_t v = 0;

        fpga_read_coeff(adr[i], &v);

        if (v != pat[i])
        {
            LOG_ERR("  addr %u: got 0x%04X, expected 0x%04X",
                    (unsigned)adr[i], (unsigned)v, (unsigned)pat[i]);
            bad2++;
        }
    }

    LOG_INF("[T2] 8 single coefficients write/read-back: %d/8 OK -> %s",
            8 - bad2, bad2 ? "FAIL" : "OK");
    if (bad2)
    {
        fails++;
        LOG_ERR("  hint: every value exactly half of what was written = SPI too fast or wrong SPI mode");
        LOG_ERR("        all 0000 = MISO or CS not reaching the FPGA;  all 0FFF/FFFF = MISO stuck high");
    }

    /* ---- T3: whole polynomial ---- */
    make_poly(tp_in, 1);

    c0 = k_cycle_get_32();
    int rw = fpga_write_poly(tp_in);
    uint32_t w_us = us_since(c0);

    c0 = k_cycle_get_32();
    int rr = fpga_read_poly(tp_hw);
    uint32_t r_us = us_since(c0);

    int bad3 = (rw < 0 || rr < 0) ? NTT_N : count_mismatch(tp_hw, tp_in, "readback");

    LOG_INF("[T3] 256-coefficient write/read-back: %d mismatches (write %u.%u ms, read %u.%u ms) -> %s",
            bad3, MS_INT(w_us), MS_FRAC(w_us), MS_INT(r_us), MS_FRAC(r_us),
            bad3 ? "FAIL" : "OK");
    if (bad3) { fails++; }

    /* ---- T4: one NTT on the FPGA vs the FIPS 203 reference ---- */
    make_poly(tp_in, 2);

    uint8_t pre = 0;
    fpga_read_status(&pre);
    bool stale = (pre & FPGA_STATUS_DONE) != 0;

    c0 = k_cycle_get_32();
    fpga_write_poly(tp_in);
    w_us = us_since(c0);

    c0 = k_cycle_get_32();
    fpga_start();
    int rc = 0;
    if (stale)
    {
        k_busy_wait(2000);
    }
    else
    {
        rc = fpga_wait_done(100);
    }
    uint32_t c_us = us_since(c0);

    c0 = k_cycle_get_32();
    fpga_read_poly(tp_hw);
    r_us = us_since(c0);

    ntt_reference(tp_in, tp_sw);

    int bad4 = (rc < 0) ? NTT_N : count_mismatch(tp_hw, tp_sw, "ntt");

    LOG_INF("[T4] NTT on FPGA vs FIPS 203 reference: %d mismatches -> %s",
            bad4, bad4 ? "FAIL" : "PASS");
    LOG_INF("     load %u.%u ms | start+wait %u.%u ms | read %u.%u ms",
            MS_INT(w_us), MS_FRAC(w_us), MS_INT(c_us), MS_FRAC(c_us),
            MS_INT(r_us), MS_FRAC(r_us));
    if (bad4) { fails++; }

    /* software baseline: same NTT in plain C on the nRF5340, average of 50 */
    c0 = k_cycle_get_32();
    for (int i = 0; i < 50; i++)
    {
        ntt_reference(tp_in, tp_sw);
    }
    uint32_t sw_us = us_since(c0) / 50;

    LOG_INF("     software NTT (plain C, nRF5340): %u us", (unsigned)sw_us);

    /* ---- T5: a second NTT (the FPGA's DONE flag is already set) ---- */
    make_poly(tp_in, 3);
    int rn = ntt_compute(tp_in, tp_hw);
    ntt_reference(tp_in, tp_sw);
    int bad5 = (rn < 0) ? NTT_N : count_mismatch(tp_hw, tp_sw, "ntt2");

    LOG_INF("[T5] second NTT on the FPGA: %d mismatches -> %s",
            bad5, bad5 ? "FAIL" : "PASS");
    if (bad5) { fails++; }

    /* ---- T6: forward + inverse NTT inside the FPGA must give back the input ---- */
    make_poly(tp_in, 4);
    int r6 = ntt_roundtrip(tp_in, tp_hw);
    int bad6 = (r6 < 0) ? NTT_N : count_mismatch(tp_hw, tp_in, "roundtrip");

    LOG_INF("[T6] forward + inverse NTT on the FPGA gives back the input: %d mismatches -> %s",
            bad6, bad6 ? "FAIL" : "PASS");
    if (bad6)
    {
        fails++;
        LOG_ERR("  hint: T6 needs the v4 bitstream (inverse command + DONE-flag fix)");
    }

        if (fails == 0)
    {
        LOG_INF("RESULT: ALL TESTS PASSED");
#if FPGA_SWEEP
        fpga_clock_sweep();
#endif
    }
    else
    {
        LOG_ERR("RESULT: %d TEST(S) FAILED", fails);
    }

    while (1)
    {
        k_sleep(K_SECONDS(10));
    }
}
#endif /* FPGA_BRINGUP */
int main(void)
{
    int ret;

    LOG_INF("=================================");
    LOG_INF("PQC Wearable Firmware Booting");
    LOG_INF("=================================");

    /* -- Hardware Layer -- */
    gpio_manager_init();
    gpio_led_on();

#if FPGA_BRINGUP
    fpga_bringup();   /* never returns */
#endif

#if SENSOR_BRINGUP
    sensor_bringup();   /* never returns */
#endif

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

    /* -- FPGA Accelerator -- */
    ret = ntt_accelerator_init();
    if (ret < 0)
    {
        LOG_WRN("NTT accelerator init failed (%d) - continuing", ret);
    }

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

    /* -- Start RTOS Threads -- */
    start_tasks();

    /* Main thread sleeps forever */
    while (1)
    {
        k_sleep(K_SECONDS(10));
    }

    return 0;
}
