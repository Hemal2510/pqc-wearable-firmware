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

/* ─── Functions ──────────────────────────── */
int           sensor_manager_init(void);
sensor_data_t sensor_manager_read(void);
bool          sensor_manager_data_valid(uint32_t ir);

#endif