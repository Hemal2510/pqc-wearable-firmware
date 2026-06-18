#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "fpga_bridge.h"
#include "spi_manager.h"
#include "interrupt_manager.h"
#include "gpio_manager.h"

LOG_MODULE_REGISTER(fpga_bridge, LOG_LEVEL_INF);

/* ─── Timeout waiting for FPGA ───────────── */
#define FPGA_TIMEOUT_MS     K_MSEC(100)

/* ─── Init ───────────────────────────────── */
int fpga_bridge_init(void)
{
    LOG_INF("Initializing FPGA Bridge...");

    /* Reset FPGA state machine on boot */
    int ret = fpga_bridge_reset();
    if (ret < 0)
    {
        LOG_ERR("FPGA reset failed");
        return ret;
    }

    /* Enable FPGA done interrupt */
    gpio_manager_enable_fpga_int();

    LOG_INF("FPGA Bridge initialized");

    return 0;
}

/* ─── Send Command + Data ────────────────── */
int fpga_bridge_send_data(uint8_t        cmd,
                          const uint8_t *data,
                          size_t         len)
{
    int ret;

    /* Send command byte first */
    uint8_t header[2] = {cmd, (uint8_t)len};

    ret = spi_manager_write(header, sizeof(header));
    if (ret < 0)
    {
        LOG_ERR("Failed to send command 0x%02X", cmd);
        return ret;
    }

    /* Send data if any */
    if (data != NULL && len > 0)
    {
        ret = spi_manager_write(data, len);
        if (ret < 0)
        {
            LOG_ERR("Failed to send data");
            return ret;
        }
    }

    LOG_DBG("Sent CMD=0x%02X LEN=%d", cmd, len);

    return 0;
}

/* ─── Read Result ────────────────────────── */
int fpga_bridge_read_result(uint8_t *buf,
                            size_t   len)
{
    /* Send read command */
    uint8_t cmd = FPGA_CMD_READ_RESULT;
    int ret = spi_manager_write(&cmd, 1);
    if (ret < 0)
    {
        LOG_ERR("Failed to send READ_RESULT command");
        return ret;
    }

    /* Read result data */
    ret = spi_manager_read(buf, len);
    if (ret < 0)
    {
        LOG_ERR("Failed to read result");
        return ret;
    }

    LOG_DBG("Read %d bytes from FPGA", len);

    return 0;
}

/* ─── Wait For FPGA Done (interrupt driven) ─ */
int fpga_bridge_wait_done(void)
{
    struct k_sem *fpga_sem =
        interrupt_manager_get_fpga_sem();

    /* Sleep until FPGA pulls DONE pin HIGH */
    /* Timeout after 100ms to avoid deadlock */
    int ret = k_sem_take(fpga_sem, FPGA_TIMEOUT_MS);

    if (ret == -EAGAIN)
    {
        LOG_ERR("FPGA timeout — computation took too long");
        return -ETIMEDOUT;
    }

    LOG_DBG("FPGA computation complete");

    return 0;
}

/* ─── Reset FPGA ─────────────────────────── */
int fpga_bridge_reset(void)
{
    uint8_t cmd = FPGA_CMD_RESET;

    int ret = spi_manager_write(&cmd, 1);
    if (ret < 0)
    {
        LOG_ERR("FPGA reset command failed");
        return ret;
    }

    /* Give FPGA time to reset */
    k_msleep(5);

    LOG_INF("FPGA reset complete");

    return 0;
}

/* ─── Get Status ─────────────────────────── */
uint8_t fpga_bridge_get_status(void)
{
    uint8_t cmd    = FPGA_CMD_STATUS;
    uint8_t status = FPGA_STATUS_ERROR;

    spi_manager_write(&cmd, 1);
    spi_manager_read(&status, 1);

    return status;
}