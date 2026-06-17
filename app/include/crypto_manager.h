#ifndef CRYPTO_MANAGER_H
#define CRYPTO_MANAGER_H

#include "sensor_manager.h"

typedef enum
{
    CRYPTO_IDLE,
    CRYPTO_PROCESSING,
    CRYPTO_COMPLETE,
    CRYPTO_ERROR

} crypto_status_t;

int crypto_manager_init(void);

crypto_status_t crypto_manager_get_status(void);

void crypto_manager_process_sensor_data(
    sensor_data_t *data);

#endif