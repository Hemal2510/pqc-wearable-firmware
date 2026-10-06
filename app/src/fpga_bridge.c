#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <errno.h>

#include "fpga_bridge.h"
#include "spi_manager.h"

LOG_MODULE_REGISTER(fpga_bridge, LOG_LEVEL_INF);

/* ---- Init ------------------------------------------------------------ */
int fpga_bridge_init(void)
{
    uint8_t st = 0xFF;

    LOG_INF("Initializing FPGA Bridge...");

    int ret = fpga_read_status(&st);
    if (ret < 0)
    {
        LOG_ERR("FPGA status read failed (%d)", ret);
        return ret;
    }

    LOG_INF("FPGA status byte = 0x%02X", st);

    if (st == 0xFF)
    {
        LOG_WRN("Status 0xFF: the FPGA is not answering (wiring / power / bitstream?)");
        return -ENODEV;
    }

    LOG_INF("FPGA Bridge initialized");

    return 0;
}

/* ---- Single commands ---------------------------------------------------- */
int fpga_write_coeff(uint8_t addr, uint16_t value)
{
    uint8_t tx[4] = { FPGA_CMD_WRITE_COEFF, addr,
                      (uint8_t)(value >> 8), (uint8_t)(value & 0xFF) };

    return spi_manager_frame(tx, NULL, sizeof(tx));
}

int fpga_read_coeff(uint8_t addr, uint16_t *value)
{
    uint8_t tx[4] = { FPGA_CMD_READ_COEFF, addr, 0, 0 };
    uint8_t rx[4] = { 0 };

    int ret = spi_manager_frame(tx, rx, sizeof(tx));
    if (ret < 0)
    {
        return ret;
    }

    *value = ((uint16_t)rx[2] << 8) | rx[3];

    return 0;
}

int fpga_start(void)
{
    uint8_t tx = FPGA_CMD_START;

    return spi_manager_frame(&tx, NULL, 1);
}

int fpga_start_inv(void)
{
    uint8_t tx = FPGA_CMD_START_INV;

    return spi_manager_frame(&tx, NULL, 1);
}

int fpga_read_status(uint8_t *status)
{
    uint8_t tx[2] = { FPGA_CMD_READ_STATUS, 0 };
    uint8_t rx[2] = { 0 };

    int ret = spi_manager_frame(tx, rx, sizeof(tx));
    if (ret < 0)
    {
        return ret;
    }

    *status = rx[1];

    return 0;
}

/* The FPGA has no DONE pin, so we poll the status byte over SPI. */
int fpga_wait_done(uint32_t timeout_ms)
{
    int64_t end = k_uptime_get() + timeout_ms;
    uint8_t st = 0;

    do
    {
        int ret = fpga_read_status(&st);
        if (ret < 0)
        {
            return ret;
        }

        if (st & FPGA_STATUS_DONE)
        {
            return 0;
        }
    } while (k_uptime_get() < end);

    LOG_ERR("FPGA timeout (status 0x%02X)", st);

    return -ETIMEDOUT;
}

/* ---- Whole polynomial --------------------------------------------------- */
int fpga_write_poly(const uint16_t *poly)
{
    for (int i = 0; i < FPGA_NUM_COEFFS; i++)
    {
        int ret = fpga_write_coeff((uint8_t)i, poly[i]);
        if (ret < 0)
        {
            return ret;
        }
    }

    return 0;
}

int fpga_read_poly(uint16_t *poly)
{
    for (int i = 0; i < FPGA_NUM_COEFFS; i++)
    {
        int ret = fpga_read_coeff((uint8_t)i, &poly[i]);
        if (ret < 0)
        {
            return ret;
        }
    }

    return 0;
}

/* ---- Older names ----------------------------------------------------------- */
int fpga_bridge_wait_done(void)
{
    return fpga_wait_done(100);
}

int fpga_bridge_reset(void)
{
    /* The FPGA has no reset command; its reset is the board's RST. */
    uint8_t st = 0;

    return fpga_read_status(&st);
}

uint8_t fpga_bridge_get_status(void)
{
    uint8_t st = 0xFF;

    if (fpga_read_status(&st) < 0)
    {
        return 0xFF;
    }

    return st;
}
