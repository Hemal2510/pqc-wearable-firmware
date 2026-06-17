#include "crypto_manager.h"

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(crypto_manager,
                    LOG_LEVEL_INF);

static crypto_status_t crypto_status =
    CRYPTO_IDLE;

int crypto_manager_init(void)
{
    LOG_INF("Crypto Manager Initialized");

    crypto_status = CRYPTO_IDLE;

    return 0;
}

crypto_status_t crypto_manager_get_status(void)
{
    return crypto_status;
}

void crypto_manager_process_sensor_data(
    sensor_data_t *data)
{
    crypto_status = CRYPTO_PROCESSING;

    LOG_INF("Processing Sensor Data");

    LOG_INF("Heart Rate = %d",
            data->heart_rate);

    LOG_INF("SpO2 = %d",
            data->spo2);

    crypto_status = CRYPTO_COMPLETE;

    LOG_INF("Crypto Processing Complete");
}