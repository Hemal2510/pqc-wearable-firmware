#include "sensor_manager.h"

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(sensor_manager, LOG_LEVEL_INF);

int sensor_manager_init(void)
{
    LOG_INF("Sensor Manager Initialized");

    return 0;
}

sensor_data_t sensor_manager_read(void)
{
    sensor_data_t data;

    data.heart_rate = 72;
    data.spo2 = 98;

    LOG_INF("HR=%d BPM, SpO2=%d%%",
            data.heart_rate,
            data.spo2);

    return data;
}