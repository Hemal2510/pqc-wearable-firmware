#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "tasks.h"

LOG_MODULE_REGISTER(main_module, LOG_LEVEL_INF);

int main(void)
{
    LOG_INF("PQC Wearable Firmware Booting");

    start_tasks();

    return 0;
}