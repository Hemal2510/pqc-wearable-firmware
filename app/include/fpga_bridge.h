#ifndef FPGA_BRIDGE_H
#define FPGA_BRIDGE_H

#include <stdint.h>
#include <stddef.h>
#include <zephyr/kernel.h>

/*
 * Protocol of the FPGA's spi_slave.v (SPI mode 0, one CS frame per command):
 *   0x01 WRITE_COEFF : cmd, addr, data_hi, data_lo
 *   0x02 READ_COEFF  : cmd, addr, 0, 0      -> data_hi, data_lo come back in bytes 3 and 4
 *   0x03 START       : cmd                  -> starts the NTT
 *   0x04 READ_STATUS : cmd, 0               -> status comes back in byte 2
 */
#define FPGA_CMD_WRITE_COEFF    0x01
#define FPGA_CMD_READ_COEFF     0x02
#define FPGA_CMD_START          0x03
#define FPGA_CMD_READ_STATUS    0x04
#define FPGA_CMD_START_INV      0x05   /* needs the v4 bitstream */

/* Status byte bits */
#define FPGA_STATUS_DONE        0x01
#define FPGA_STATUS_BUSY        0x02
#define FPGA_STATUS_ERROR       0x04

#define FPGA_NUM_COEFFS         256

/* ---- Functions ------------------------------------------------------ */
int fpga_bridge_init(void);

int fpga_write_coeff(uint8_t addr, uint16_t value);
int fpga_read_coeff(uint8_t addr, uint16_t *value);
int fpga_start(void);
int fpga_start_inv(void);                    /* inverse NTT + x 3303 scaling, in place */
int fpga_read_status(uint8_t *status);
int fpga_wait_done(uint32_t timeout_ms);

int fpga_write_poly(const uint16_t *poly);   /* 256 coefficients */
int fpga_read_poly(uint16_t *poly);

/* Kept so older code still links */
int     fpga_bridge_wait_done(void);
int     fpga_bridge_reset(void);
uint8_t fpga_bridge_get_status(void);

void fpga_stats_reset(void);
void fpga_stats_print(const char *tag);

/* v5 bitstream: burst frames, fast status, soft reset */
void fpga_bridge_set_burst(bool on);     /* false = per-coefficient protocol (v4/v5), true = burst (v5 only) */
bool fpga_bridge_get_burst(void);
int  fpga_soft_reset(void);              /* v5 only */
 
/* measurement helpers */
void fpga_stats_reset(void);
void fpga_stats_get(uint32_t *load_us, uint32_t *core_us, uint32_t *read_us, uint32_t *frames);
void fpga_stats_print(const char *tag);

#endif
