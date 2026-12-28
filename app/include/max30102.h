#ifndef MAX30102_H
#define MAX30102_H

#include <stdint.h>
#include <stdbool.h>

/* ─── I2C Address ────────────────────────── */
#define MAX30102_I2C_ADDR       0x57

/* ─── Register Addresses ─────────────────── */
#define MAX30102_REG_INT_STATUS1    0x00
#define MAX30102_REG_INT_ENABLE1    0x02
#define MAX30102_REG_FIFO_WR_PTR    0x04
#define MAX30102_REG_FIFO_RD_PTR    0x06
#define MAX30102_REG_FIFO_DATA      0x07
#define MAX30102_REG_FIFO_CONFIG    0x08
#define MAX30102_REG_MODE_CONFIG    0x09
#define MAX30102_REG_SPO2_CONFIG    0x0A
#define MAX30102_REG_LED1_PA        0x0C
#define MAX30102_REG_LED2_PA        0x0D
#define MAX30102_REG_PART_ID        0xFF

/* ─── Register Values ────────────────────── */
#define MAX30102_PART_ID            0x15
#define MAX30102_RESET              0x40
#define MAX30102_MODE_SPO2          0x03
#define MAX30102_SPO2_CONFIG_VAL    0x47
#define MAX30102_FIFO_CONFIG_VAL    0x10
#define MAX30102_LED_POWER          0x3F
#define MAX30102_INT_PPG_RDY        0x40

/* ─── FIFO ───────────────────────────────── */
#define MAX30102_SAMPLE_HZ (50U << CONFIG_WEARABLE_SENSOR_RATE_CODE)
#define MAX30102_BYTES_PER_SAMPLE   6
#define MAX30102_FIFO_DEPTH         32

/* ─── Functions ──────────────────────────── */
int  max30102_init(void);
struct max30102_sample {
    uint32_t red;
    uint32_t ir;
};

int max30102_read_batch(struct max30102_sample *samples);
int max30102_set_active(bool active);
int max30102_set_search(bool search);
int  max30102_read_fifo(uint32_t *red, uint32_t *ir);
void max30102_clear_interrupt(void);
bool max30102_data_ready(void);

#endif