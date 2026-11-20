#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

#include "spi_manager.h"

LOG_MODULE_REGISTER(spi_manager, LOG_LEVEL_INF);

/*
 * Chip select: we drive it ourselves, so every FPGA command is exactly ONE
 * CS frame (that is what the FPGA's spi_slave expects).
 *
 * To use another DK pin change these two lines:
 *   gpio0 = pins named P0.xx,  gpio1 = pins named P1.xx
 */
#define FPGA_CS_PORT_NODE  DT_NODELABEL(gpio1)
#define FPGA_CS_PIN        12
#define CS_SETUP_US     3
#define CS_HOLD_US      3
#define CS_GAP_US       5

#define SPI_DEFAULT_HZ  250000

static const struct device *spi_dev;
static const struct device *gpio0_dev;

/*
 * SPI mode 0 (CPOL=0, CPHA=0), MSB first, 8-bit words.
 *
 * Two config structs on purpose: the Zephyr SPI driver only re-applies a
 * config (including a new frequency) when it sees a DIFFERENT config
 * pointer. Editing .frequency in one static struct would silently keep the
 * old clock. set_frequency() therefore alternates between a and b.
 */
static struct spi_config spi_cfg_a = {
    .frequency = SPI_DEFAULT_HZ,
    .operation = SPI_WORD_SET(8) | SPI_TRANSFER_MSB | SPI_OP_MODE_MASTER,
    .slave     = 0,
};
static struct spi_config spi_cfg_b;
static struct spi_config *spi_cfg_p = &spi_cfg_a;

/* ---- Init ---------------------------------------------------------- */
int spi_manager_init(void)
{
    LOG_INF("Initializing SPI Manager...");

    spi_dev   = DEVICE_DT_GET(DT_NODELABEL(arduino_spi));
    gpio0_dev = DEVICE_DT_GET(FPGA_CS_PORT_NODE);

    if (!device_is_ready(spi_dev))
    {
        LOG_ERR("SPI device not ready");
        return -ENODEV;
    }

    if (!device_is_ready(gpio0_dev))
    {
        LOG_ERR("GPIO port for the chip select is not ready");
        return -ENODEV;
    }

    /* CS idles high (not selected) */
    int ret = gpio_pin_configure(gpio0_dev, FPGA_CS_PIN, GPIO_OUTPUT_HIGH);
    if (ret < 0)
    {
        LOG_ERR("CS pin configure failed (%d)", ret);
        return ret;
    }

    LOG_INF("SPI device ready: mode 0, %u Hz, CS pin %d driven by software",
            (unsigned)spi_cfg_p->frequency, FPGA_CS_PIN);

    return 0;
}

int spi_manager_set_frequency(uint32_t hz)
{
    struct spi_config *next = (spi_cfg_p == &spi_cfg_a) ? &spi_cfg_b : &spi_cfg_a;

    *next = *spi_cfg_p;
    next->frequency = hz;
    spi_cfg_p = next;

    LOG_INF("SPI clock set to %u Hz", (unsigned)hz);

    return 0;
}

uint32_t spi_manager_get_frequency(void)
{
    return spi_cfg_p->frequency;
}

/* ---- One CS frame --------------------------------------------------- */
int spi_manager_frame(const uint8_t *tx, uint8_t *rx, size_t len)
{
    struct spi_buf txb = { .buf = (void *)tx, .len = len };
    struct spi_buf_set txs = { .buffers = &txb, .count = 1 };

    struct spi_buf rxb = { .buf = rx, .len = len };
    struct spi_buf_set rxs = { .buffers = &rxb, .count = 1 };

    gpio_pin_set_raw(gpio0_dev, FPGA_CS_PIN, 0);     /* select   */
    k_busy_wait(CS_SETUP_US);

    int ret = spi_transceive(spi_dev, spi_cfg_p,
                             tx ? &txs : NULL,
                             rx ? &rxs : NULL);

    k_busy_wait(CS_HOLD_US);
    gpio_pin_set_raw(gpio0_dev, FPGA_CS_PIN, 1);     /* deselect */
    k_busy_wait(CS_GAP_US);

    if (ret < 0)
    {
        LOG_ERR("SPI frame failed (%d)", ret);
    }

    return ret;
}

/* ---- Older helpers --------------------------------------------------- */
int spi_manager_transfer(const uint8_t *tx_buf, uint8_t *rx_buf, size_t len)
{
    return spi_manager_frame(tx_buf, rx_buf, len);
}

int spi_manager_write(const uint8_t *tx_buf, size_t len)
{
    return spi_manager_frame(tx_buf, NULL, len);
}

int spi_manager_read(uint8_t *rx_buf, size_t len)
{
    return spi_manager_frame(NULL, rx_buf, len);
}