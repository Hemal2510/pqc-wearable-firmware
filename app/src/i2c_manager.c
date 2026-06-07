#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(i2c_manager, LOG_LEVEL_INF);

static const struct device *i2c_dev;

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

int i2c_scan_bus(void)
{
    uint8_t dummy = 0;

    LOG_INF("Scanning I2C bus...");

    for (uint8_t addr = 0x08; addr <= 0x77; addr++)
    {
        int ret = i2c_write(
            i2c_dev,
            &dummy,
            1,
            addr
        );

        if (ret == 0)
        {
            LOG_INF("Found device at 0x%02X", addr);
        }
    }

    return 0;
}