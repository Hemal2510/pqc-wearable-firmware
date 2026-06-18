#ifndef INTERRUPT_MANAGER_H
#define INTERRUPT_MANAGER_H

#include <zephyr/kernel.h>

int interrupt_manager_init(void);

/* sensor_task calls this to wait for data */
struct k_sem *interrupt_manager_get_sem(void);

#endif