#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

#include "spi_manager.h"

LOG_MODULE_REGISTER(spi_manager, LOG_LEVEL_INF);

/* Keep CS active over the entire SPIM transfer, including DMA chunks. */
static const struct gpio_dt_spec chip_select =
    GPIO_DT_SPEC_GET_BY_IDX(DT_NODELABEL(arduino_spi), cs_gpios, 0);

#define CS_SETUP_US     3
#define CS_HOLD_US      3
#define CS_GAP_US       5

#define SPI_DEFAULT_HZ  250000

static const struct device *spi_dev;
static K_MUTEX_DEFINE(spi_owner);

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

    if (!device_is_ready(spi_dev))
    {
        LOG_ERR("SPI device not ready");
        return -ENODEV;
    }

    if (!gpio_is_ready_dt(&chip_select))
    {
        LOG_ERR("GPIO port for the chip select is not ready");
        return -ENODEV;
    }

    /* CS idles high (not selected) */
    int ret = gpio_pin_configure_dt(&chip_select, GPIO_OUTPUT_INACTIVE);
    if (ret < 0)
    {
        LOG_ERR("CS pin configure failed (%d)", ret);
        return ret;
    }

    LOG_INF("SPI device ready: mode 0, %u Hz, CS pin %d driven by software",
            (unsigned)spi_cfg_p->frequency, chip_select.pin);

    return 0;
}

int spi_manager_set_frequency(uint32_t hz)
{
    if (hz != 250000 && hz != 500000 && hz != 1000000 && hz != 2000000) {
        return -EINVAL;
    }

    k_mutex_lock(&spi_owner, K_FOREVER);
    struct spi_config *next = (spi_cfg_p == &spi_cfg_a) ? &spi_cfg_b : &spi_cfg_a;

    *next = *spi_cfg_p;
    next->frequency = hz;
    spi_cfg_p = next;
    k_mutex_unlock(&spi_owner);

    LOG_INF("SPI clock set to %u Hz", (unsigned)hz);

    return 0;
}

uint32_t spi_manager_get_frequency(void)
{
    k_mutex_lock(&spi_owner, K_FOREVER);
    uint32_t hz = spi_cfg_p->frequency;
    k_mutex_unlock(&spi_owner);
    return hz;
}

/* ---- One CS frame --------------------------------------------------- */
int spi_manager_frame(const uint8_t *tx, uint8_t *rx, size_t len)
{
    struct spi_buf txb = { .buf = (void *)tx, .len = len };
    struct spi_buf_set txs = { .buffers = &txb, .count = 1 };

    struct spi_buf rxb = { .buf = rx, .len = len };
    struct spi_buf_set rxs = { .buffers = &rxb, .count = 1 };

    k_mutex_lock(&spi_owner, K_FOREVER);
    int ret = gpio_pin_set_dt(&chip_select, 1);
    if (!ret) {
        k_busy_wait(CS_SETUP_US);
        ret = spi_transceive(spi_dev, spi_cfg_p, tx ? &txs : NULL, rx ? &rxs : NULL);
        k_busy_wait(CS_HOLD_US);
        int cs_ret = gpio_pin_set_dt(&chip_select, 0);
        if (!ret) {
            ret = cs_ret;
        }
        k_busy_wait(CS_GAP_US);
    }
    k_mutex_unlock(&spi_owner);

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