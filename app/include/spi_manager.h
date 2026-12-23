#ifndef SPI_MANAGER_H
#define SPI_MANAGER_H

#include <stdint.h>
#include <stddef.h>

/* ---- Init ---------------------------------------------------------- */
int      spi_manager_init(void);

/* The qualification range is 250 kHz to 4 MHz. Board default is 250 kHz. */
int      spi_manager_set_frequency(uint32_t hz);
uint32_t spi_manager_get_frequency(void);

/* ---- One chip-select frame ------------------------------------------
 * CS low -> clock `len` bytes full duplex -> CS high.
 * tx may be NULL (zeros are clocked out), rx may be NULL (data ignored). */
int spi_manager_frame(const uint8_t *tx, uint8_t *rx, size_t len);

/* ---- Older helpers (each call is its own CS frame) ---------------- */
int spi_manager_transfer(const uint8_t *tx_buf, uint8_t *rx_buf, size_t len);
int spi_manager_write(const uint8_t *tx_buf, size_t len);
int spi_manager_read(uint8_t *rx_buf, size_t len);

#endif