#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>

#include "i2c_manager.h"

LOG_MODULE_REGISTER(i2c_manager, LOG_LEVEL_INF);

/* ─── I2C Device ─────────────────────────── */
static const struct device *i2c_dev;

/* ─── Init ───────────────────────────────── */
int i2c_manager_init(void)
{
    LOG_INF("I2C Manager Init");

    i2c_dev = DEVICE_DT_GET(DT_NODELABEL(arduino_i2c));

    if (!device_is_ready(i2c_dev))
    {
        LOG_ERR("I2C device not ready");
        return -1;
    }

    LOG_INF("I2C device ready");

    return 0;
}

/* ─── Device Access ──────────────────────── */
const struct device *i2c_manager_get_dev(void)
{
    return i2c_dev;
}

/* ─── Write Single Register ──────────────── */
int i2c_manager_write_reg(uint8_t dev_addr,
                          uint8_t reg_addr,
                          uint8_t value)
{
    /* Pack register address + value into one buffer */
    uint8_t buf[2] = {reg_addr, value};

    int ret = i2c_write(i2c_dev,
                        buf,
                        sizeof(buf),
                        dev_addr);

    if (ret < 0)
    {
        LOG_ERR("I2C write failed: reg=0x%02X err=%d",
                reg_addr, ret);
    }

    return ret;
}

/* ─── Read Single Register ───────────────── */
int i2c_manager_read_reg(uint8_t dev_addr,
                         uint8_t reg_addr,
                         uint8_t *value)
{
    int ret = i2c_write_read(i2c_dev,
                             dev_addr,
                             &reg_addr, 1,
                             value,     1);

    if (ret < 0)
    {
        LOG_ERR("I2C read failed: reg=0x%02X err=%d",
                reg_addr, ret);
    }

    return ret;
}

/* ─── Read Multiple Registers ────────────── */
int i2c_manager_read_regs(uint8_t dev_addr,
                          uint8_t reg_addr,
                          uint8_t *buf,
                          uint32_t len)
{
    int ret = i2c_write_read(i2c_dev,
                             dev_addr,
                             &reg_addr, 1,
                             buf,       len);

    if (ret < 0)
    {
        LOG_ERR("I2C burst read failed: reg=0x%02X err=%d",
                reg_addr, ret);
    }

    return ret;
}

/* ─── Bus Scan (debug only) ──────────────── */
int i2c_scan_bus(void)
{
    uint8_t dummy = 0;

    LOG_INF("Scanning I2C bus...");

    for (uint8_t addr = 0x08; addr <= 0x77; addr++)
    {
        int ret = i2c_write(i2c_dev,
                            &dummy,
                            1,
                            addr);

        if (ret == 0)
        {
            LOG_INF("Found device at 0x%02X", addr);
        }
    }

    return 0;
}