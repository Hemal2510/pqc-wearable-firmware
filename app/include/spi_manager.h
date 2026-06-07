#ifndef SPI_MANAGER_H
#define SPI_MANAGER_H
#include <stdint.h>
#include <stddef.h>

int spi_manager_init(void);

int spi_manager_transfer(
    const uint8_t *tx_data,
    uint8_t *rx_data,
    size_t len
);

#endif