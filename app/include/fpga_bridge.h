#ifndef FPGA_BRIDGE_H
#define FPGA_BRIDGE_H

#include <stdint.h>
#include <stddef.h>
#include <zephyr/kernel.h>

/* ─── Commands ───────────────────────────── */
#define FPGA_CMD_NTT_COMPUTE    0x01
#define FPGA_CMD_STATUS         0x02
#define FPGA_CMD_READ_RESULT    0x03
#define FPGA_CMD_RESET          0x04

/* ─── Status ─────────────────────────────── */
#define FPGA_STATUS_IDLE        0x00
#define FPGA_STATUS_BUSY        0x01
#define FPGA_STATUS_DONE        0x02
#define FPGA_STATUS_ERROR       0xFF

/* ─── Functions ──────────────────────────── */
int  fpga_bridge_init(void);
int  fpga_bridge_send_data(uint8_t  cmd,
                           const uint8_t *data,
                           size_t   len);
int  fpga_bridge_read_result(uint8_t *buf,
                             size_t   len);
int  fpga_bridge_wait_done(void);  
int  fpga_bridge_reset(void);
uint8_t fpga_bridge_get_status(void);

#endif