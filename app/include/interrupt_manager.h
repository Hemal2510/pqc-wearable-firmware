#ifndef INTERRUPT_MANAGER_H
#define INTERRUPT_MANAGER_H

#include <zephyr/kernel.h>

int interrupt_manager_init(void);

/* sensor_task calls this to wait for MAX30102 data */
struct k_sem *interrupt_manager_get_sem(void);

/* ntt_accelerator calls this to wait for FPGA done */
void interrupt_manager_enable_fpga_done(void);
struct k_sem *interrupt_manager_get_fpga_sem(void);

#endif