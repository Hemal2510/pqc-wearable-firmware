#ifndef SENSOR_MANAGER_H
#define SENSOR_MANAGER_H

typedef struct
{
    int heart_rate;
    int spo2;

} sensor_data_t;

int sensor_manager_init(void);

sensor_data_t sensor_manager_read(void);

#endif