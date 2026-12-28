#ifndef SENSOR_MANAGER_H
#define SENSOR_MANAGER_H

#include <stdint.h>
#include <stdbool.h>

/* ─── Sensor Data ────────────────────────── */
typedef struct
{
    int      heart_rate;   /* BPM */
    int      spo2;         /* percentage 0-100 */
    uint32_t raw_red;      /* raw RED LED ADC value */
    uint32_t raw_ir;       /* raw IR LED ADC value */
    bool     valid;        /* true if data is valid */

} sensor_data_t;

/* ─── Bring-up / debug numbers (integers, so no float printf is needed) ─── */
typedef struct
{
    bool    finger;        /* IR above threshold */
    uint8_t warmup_pct;    /* 0..100 until the first analysis window is full */
    int     quality_x100;  /* autocorrelation peak x100 (needs >= 40) */
    int     r_x100;        /* ratio-of-ratios R x100 */
    int     pi_x100;       /* IR AC/DC (RMS) in percent x100 */
    int     fs_x10;        /* measured sample rate in Hz x10 */

} sensor_debug_t;

/* ─── Functions ──────────────────────────── */
int           sensor_manager_init(void);
int           sensor_manager_set_active(bool active);
bool          sensor_manager_searching(void);
sensor_data_t sensor_manager_read(void);   /* drains the FIFO, updates HR/SpO2 */
bool          sensor_manager_data_valid(uint32_t ir);
void          sensor_manager_get_debug(sensor_debug_t *out);

#endif