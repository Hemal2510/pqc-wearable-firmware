#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "tasks.h"

void start_tasks(void)
{
    printk("Task system initialized\n");
}