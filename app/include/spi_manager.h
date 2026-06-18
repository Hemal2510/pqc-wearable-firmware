#ifndef SPI_MANAGER_H
#define SPI_MANAGER_H

#include <stdint.h>
#include <stddef.h>

/* ─── Init ───────────────────────────────── */
int spi_manager_init(void);

/* ─── Transfer ───────────────────────────── */
/* Full duplex — send and receive at same time */
int spi_manager_transfer(const uint8_t *tx_buf,
                         uint8_t       *rx_buf,
                         size_t         len);

/* TX only — don't care about response */
int spi_manager_write(const uint8_t *tx_buf,
                      size_t         len);

/* RX only — send dummy bytes to clock in data */
int spi_manager_read(uint8_t *rx_buf,
                     size_t   len);

#endif