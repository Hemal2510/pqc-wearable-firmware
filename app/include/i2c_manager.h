#ifndef I2C_MANAGER_H
#define I2C_MANAGER_H

#include <zephyr/drivers/i2c.h>

/* ─── Init ───────────────────────────────── */
int i2c_manager_init(void);

/* ─── Device Access ──────────────────────── */
const struct device *i2c_manager_get_dev(void);

/* ─── Register Read/Write ────────────────── */
int i2c_manager_write_reg(uint8_t dev_addr,
                          uint8_t reg_addr,
                          uint8_t value);

int i2c_manager_read_reg(uint8_t dev_addr,
                         uint8_t reg_addr,
                         uint8_t *value);

int i2c_manager_read_regs(uint8_t dev_addr,
                          uint8_t reg_addr,
                          uint8_t *buf,
                          uint32_t len);

/* ─── Debug ──────────────────────────────── */
int i2c_scan_bus(void);

#endif