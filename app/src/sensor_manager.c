#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "sensor_manager.h"
#include "max30102.h"

LOG_MODULE_REGISTER(sensor_manager, LOG_LEVEL_INF);

/* ─── Constants ──────────────────────────── */
/* IR threshold — below this means finger     */
/* not properly placed on sensor              */
#define IR_THRESHOLD    50000

/* ─── Init ───────────────────────────────── */
int sensor_manager_init(void)
{
    int ret;

    LOG_INF("Initializing Sensor Manager...");

    ret = max30102_init();
    if (ret < 0)
    {
        LOG_ERR("MAX30102 init failed (%d)", ret);
        return ret;
    }

    LOG_INF("Sensor Manager Initialized");

    return 0;
}

/* ─── Signal Validity Check ──────────────── */
bool sensor_manager_data_valid(uint32_t ir)
{
    /* If IR value is too low, finger is not  */
    /* on the sensor or contact is poor       */
    return (ir > IR_THRESHOLD);
}

/* ─── SpO2 Calculation ───────────────────── */
static int calculate_spo2(uint32_t red, uint32_t ir)
{
    if (ir == 0)
    {
        return 0;
    }

    /* Ratio of RED to IR */
    float ratio = (float)red / (float)ir;

    /* Empirical formula from MAX30102 appnote */
    int spo2 = (int)(104.0f - 17.0f * ratio);

    /* Clamp to valid physiological range */
    if (spo2 > 100) spo2 = 100;
    if (spo2 < 80)  spo2 = 80;

    return spo2;
}

/* ─── Heart Rate Calculation ─────────────── */
static int calculate_heart_rate(uint32_t ir)
{
    /*
     * TODO: Implement proper peak detection algorithm
     * when real hardware is available.
     *
     * Full implementation needs:
     * - Ring buffer of ~100 IR samples
     * - Peak detection with threshold crossing
     * - Peak-to-peak interval measurement
     * - BPM = 60000 / avg_interval_ms
     *
     * For now: return valid signal indicator
     * If IR > threshold, signal is strong enough
     */

    if (ir > IR_THRESHOLD)
    {
        /* Signal strong — placeholder until    */
        /* peak detection is implemented        */
        return 75;
    }

    return 0;
}

/* ─── Read Sensor Data ───────────────────── */
sensor_data_t sensor_manager_read(void)
{
    sensor_data_t data = {0};
    uint32_t red = 0;
    uint32_t ir  = 0;

    /* Read raw values from MAX30102 FIFO */
    int ret = max30102_read_fifo(&red, &ir);

    if (ret < 0)
    {
        LOG_WRN("FIFO read failed (%d)", ret);
        data.valid = false;
        return data;
    }

    /* Store raw values */
    data.raw_red = red;
    data.raw_ir  = ir;

    /* Check if finger is on sensor */
    data.valid = sensor_manager_data_valid(ir);

    if (!data.valid)
    {
        LOG_WRN("No finger detected (IR=%u)", ir);
        data.heart_rate = 0;
        data.spo2       = 0;
        return data;
    }

    /* Calculate HR and SpO2 */
    data.heart_rate = calculate_heart_rate(ir);
    data.spo2       = calculate_spo2(red, ir);

    LOG_INF("HR=%d BPM  SpO2=%d%%  RED=%u  IR=%u",
            data.heart_rate,
            data.spo2,
            data.raw_red,
            data.raw_ir);

    return data;
}