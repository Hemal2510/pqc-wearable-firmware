
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include "tasks.h"

int main(void)
{
    printk("PQC Wearable Firmware Booting...\n");

    start_tasks();

    return 0;
}