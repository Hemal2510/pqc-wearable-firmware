#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/logging/log.h>

#include "spi_manager.h"

LOG_MODULE_REGISTER(spi_manager, LOG_LEVEL_INF);

/* ─── SPI Device ─────────────────────────── */
static const struct device *spi_dev;

/* ─── SPI Config ─────────────────────────── */
/* Matches what FPGA expects:                 */
/* 8MHz, 8-bit words, MSB first, CPOL=0 CPHA=0 */
static struct spi_config spi_cfg = {
    .frequency = 8000000,
    .operation = SPI_WORD_SET(8)
               | SPI_TRANSFER_MSB
               | SPI_MODE_CPOL
               | SPI_OP_MODE_MASTER,
    .slave     = 0,
};
/* ─── Init ───────────────────────────────── */
int spi_manager_init(void)
{
    LOG_INF("Initializing SPI Manager...");

    spi_dev = DEVICE_DT_GET(DT_NODELABEL(arduino_spi));

    if (!device_is_ready(spi_dev))
    {
        LOG_ERR("SPI device not ready");
        return -ENODEV;
    }

    LOG_INF("SPI device ready at 8MHz");

    return 0;
}

/* ─── Full Duplex Transfer ───────────────── */
int spi_manager_transfer(const uint8_t *tx_buf,
                         uint8_t       *rx_buf,
                         size_t         len)
{
    /* TX buffer set */
    struct spi_buf tx = {
        .buf = (void *)tx_buf,
        .len = len
    };
    struct spi_buf_set tx_set = {
        .buffers = &tx,
        .count   = 1
    };

    /* RX buffer set */
    struct spi_buf rx = {
        .buf = rx_buf,
        .len = len
    };
    struct spi_buf_set rx_set = {
        .buffers = &rx,
        .count   = 1
    };

    int ret = spi_transceive(spi_dev,
                             &spi_cfg,
                             &tx_set,
                             &rx_set);

    if (ret < 0)
    {
        LOG_ERR("SPI transfer failed (%d)", ret);
    }

    return ret;
}

/* ─── Write Only ─────────────────────────── */
int spi_manager_write(const uint8_t *tx_buf,
                      size_t         len)
{
    struct spi_buf tx = {
        .buf = (void *)tx_buf,
        .len = len
    };
    struct spi_buf_set tx_set = {
        .buffers = &tx,
        .count   = 1
    };

    int ret = spi_transceive(spi_dev,
                             &spi_cfg,
                             &tx_set,
                             NULL);

    if (ret < 0)
    {
        LOG_ERR("SPI write failed (%d)", ret);
    }

    return ret;
}

/* ─── Read Only ──────────────────────────── */
int spi_manager_read(uint8_t *rx_buf,
                     size_t   len)
{
    struct spi_buf rx = {
        .buf = rx_buf,
        .len = len
    };
    struct spi_buf_set rx_set = {
        .buffers = &rx,
        .count   = 1
    };

    int ret = spi_transceive(spi_dev,
                             &spi_cfg,
                             NULL,
                             &rx_set);

    if (ret < 0)
    {
        LOG_ERR("SPI read failed (%d)", ret);
    }

    return ret;
}