#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(spi_manager, LOG_LEVEL_INF);

int spi_manager_init(void)
{
    LOG_INF("SPI Manager Init");

    return 0;
}


int spi_manager_transfer(
    const uint8_t *tx_data,
    uint8_t *rx_data,
    size_t len
)
{
    ARG_UNUSED(tx_data);
    ARG_UNUSED(rx_data);
    ARG_UNUSED(len);

    LOG_INF("SPI transfer requested");

    return 0;
}