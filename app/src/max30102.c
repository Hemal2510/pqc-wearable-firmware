#include <zephyr/kernel.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>
#include <stdbool.h>

#include "max30102.h"
#include "i2c_manager.h"

LOG_MODULE_REGISTER(max30102, LOG_LEVEL_INF);

/* ─── State ──────────────────────────────── */
static bool data_ready_flag = false;

/* ─── Private Helpers ────────────────────── */
static int write_reg(uint8_t reg, uint8_t val)
{
    return i2c_manager_write_reg(MAX30102_I2C_ADDR,
                                 reg, val);
}

static int read_reg(uint8_t reg, uint8_t *val)
{
    return i2c_manager_read_reg(MAX30102_I2C_ADDR,
                                reg, val);
}

static int read_regs(uint8_t reg,
                     uint8_t *buf,
                     uint32_t len)
{
    return i2c_manager_read_regs(MAX30102_I2C_ADDR,
                                 reg, buf, len);
}

/* ─── Init ───────────────────────────────── */
int max30102_init(void)
{
    int ret;
    uint8_t part_id;

    LOG_INF("Initializing MAX30102...");

    ret = read_reg(MAX30102_REG_PART_ID, &part_id);
    if (ret < 0)
    {
        LOG_ERR("Failed to read Part ID");
        return ret;
    }

    if (part_id != MAX30102_PART_ID)
    {
        LOG_ERR("Wrong Part ID: 0x%02X (expected 0x15)",
                part_id);
        return -ENODEV;
    }

    LOG_INF("MAX30102 found, Part ID: 0x%02X", part_id);

    ret = write_reg(MAX30102_REG_MODE_CONFIG,
                    MAX30102_RESET);
    if (ret < 0)
    {
        LOG_ERR("Reset failed");
        return ret;
    }

    k_msleep(10);

    ret = write_reg(MAX30102_REG_FIFO_CONFIG,
                    IS_ENABLED(CONFIG_WEARABLE_SENSOR_IRQ) ? 0x0f : MAX30102_FIFO_CONFIG_VAL);
    if (ret < 0)
    {
        LOG_ERR("FIFO config failed");
        return ret;
    }

    ret = write_reg(MAX30102_REG_MODE_CONFIG,
                    MAX30102_MODE_SPO2);
    if (ret < 0)
    {
        LOG_ERR("Mode config failed");
        return ret;
    }

    ret = write_reg(MAX30102_REG_SPO2_CONFIG,
                    (MAX30102_SPO2_CONFIG_VAL & 0xe0) |
                    (CONFIG_WEARABLE_SENSOR_RATE_CODE << 2) |
                    CONFIG_WEARABLE_SENSOR_PULSE_CODE);
    if (ret < 0)
    {
        LOG_ERR("SpO2 config failed");
        return ret;
    }

    ret = write_reg(MAX30102_REG_LED1_PA,
                    CONFIG_WEARABLE_SENSOR_LED);
    if (ret < 0)
    {
        LOG_ERR("LED1 power config failed");
        return ret;
    }

    ret = write_reg(MAX30102_REG_LED2_PA,
                    CONFIG_WEARABLE_SENSOR_LED);
    if (ret < 0)
    {
        LOG_ERR("LED2 power config failed");
        return ret;
    }

    ret = write_reg(MAX30102_REG_INT_ENABLE1,
                    IS_ENABLED(CONFIG_WEARABLE_SENSOR_IRQ) ? 0x80 : MAX30102_INT_PPG_RDY);
    if (ret < 0)
    {
        LOG_ERR("Interrupt enable failed");
        return ret;
    }

    uint8_t dummy;
    read_reg(MAX30102_REG_INT_STATUS1, &dummy);

    LOG_INF("MAX30102 initialized successfully");

    return 0;
}

/* ─── FIFO Read ──────────────────────────── */
int max30102_read_fifo(uint32_t *red, uint32_t *ir)
{
    int ret;
    uint8_t wr_ptr, rd_ptr;
    uint8_t raw[MAX30102_BYTES_PER_SAMPLE];

    ret = read_reg(MAX30102_REG_FIFO_WR_PTR, &wr_ptr);
    if (ret < 0)
    {
        LOG_ERR("Failed to read WR_PTR");
        return ret;
    }

    ret = read_reg(MAX30102_REG_FIFO_RD_PTR, &rd_ptr);
    if (ret < 0)
    {
        LOG_ERR("Failed to read RD_PTR");
        return ret;
    }

    uint8_t num_samples = (wr_ptr - rd_ptr) &
                          (MAX30102_FIFO_DEPTH - 1);

    if (num_samples == 0)
    {
        LOG_DBG("No samples in FIFO");
        return -ENODATA;
    }

    ret = read_regs(MAX30102_REG_FIFO_DATA,
                    raw,
                    MAX30102_BYTES_PER_SAMPLE);
    if (ret < 0)
    {
        LOG_ERR("Failed to read FIFO data");
        return ret;
    }

    *red = ((uint32_t)(raw[0] & 0x03) << 16) |
           ((uint32_t)raw[1]          << 8)  |
           ((uint32_t)raw[2]);

    *ir  = ((uint32_t)(raw[3] & 0x03) << 16) |
           ((uint32_t)raw[4]          << 8)  |
           ((uint32_t)raw[5]);

    LOG_DBG("RED=%-6u IR=%-6u", *red, *ir);

    data_ready_flag = false;

    return 0;
}

/* ─── Interrupt Handling ─────────────────── */
void max30102_clear_interrupt(void)
{
    uint8_t status;

    read_reg(MAX30102_REG_INT_STATUS1, &status);

    if (status & MAX30102_INT_PPG_RDY)
    {
        data_ready_flag = true;
    }
}

bool max30102_data_ready(void)
{
    return data_ready_flag;
}
static int reset_fifo(void)
{
    const uint8_t reset[] = {MAX30102_REG_FIFO_WR_PTR, 0, 0, 0};
    return i2c_write(i2c_manager_get_dev(), reset, sizeof(reset), MAX30102_I2C_ADDR);
}

int max30102_set_active(bool active)
{
    if (active) {
        int ret = reset_fifo();
        if (ret < 0) {
            return ret;
        }
        max30102_clear_interrupt();
    }
    return write_reg(MAX30102_REG_MODE_CONFIG, MAX30102_MODE_SPO2 | (active ? 0 : 0x80));
}

int max30102_set_search(bool search)
{
    /* Stop conversions while changing the frame configuration. Both modes
     * retain the same six-byte red/IR frame format and 18-bit pulse width. */
    int ret = max30102_set_active(false);
    uint8_t config = search ? 0x43 :
        (0x40 | (CONFIG_WEARABLE_SENSOR_RATE_CODE << 2) | CONFIG_WEARABLE_SENSOR_PULSE_CODE);
    uint8_t amplitude = search ? CONFIG_WEARABLE_SEARCH_LED : CONFIG_WEARABLE_SENSOR_LED;
    if (!ret) ret = write_reg(MAX30102_REG_SPO2_CONFIG, config);
    uint8_t red_amplitude = search && IS_ENABLED(CONFIG_WEARABLE_SEARCH_IR_ONLY) ? 0 : amplitude;
    if (!ret) ret = write_reg(MAX30102_REG_LED1_PA, red_amplitude);
    if (!ret) ret = write_reg(MAX30102_REG_LED2_PA, amplitude);
    if (!ret) ret = write_reg(MAX30102_REG_INT_ENABLE1, search ? MAX30102_INT_PPG_RDY :
                             IS_ENABLED(CONFIG_WEARABLE_SENSOR_IRQ) ? 0x80 : MAX30102_INT_PPG_RDY);
    return ret ? ret : max30102_set_active(true);
}

static uint32_t decode_channel(const uint8_t *raw)
{
    return ((uint32_t)(raw[0] & 3) << 16) | ((uint32_t)raw[1] << 8) | raw[2];
}

int max30102_read_batch(struct max30102_sample *samples)
{
    uint8_t pointers[3];
    uint8_t raw[(MAX30102_FIFO_DEPTH - 1) * MAX30102_BYTES_PER_SAMPLE];
    int ret = read_regs(MAX30102_REG_FIFO_WR_PTR, pointers, sizeof(pointers));
    if (ret < 0) {
        return ret;
    }
    if (pointers[1] & (MAX30102_FIFO_DEPTH - 1)) {
        ret = reset_fifo();
        return ret < 0 ? ret : -EOVERFLOW;
    }

    unsigned count = (pointers[0] - pointers[2]) & (MAX30102_FIFO_DEPTH - 1);
    if (count == 0) {
        return 0;
    }

    ret = read_regs(MAX30102_REG_FIFO_DATA, raw, count * MAX30102_BYTES_PER_SAMPLE);
    if (ret < 0) {
        return ret;
    }
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *frame = raw + i * MAX30102_BYTES_PER_SAMPLE;
        samples[i].red = decode_channel(frame);
        samples[i].ir = decode_channel(frame + 3);
    }
    return count;
}
