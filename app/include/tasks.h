#ifndef TASKS_H
#define TASKS_H

#include <zephyr/kernel.h>

/* ─── Message Queue Access ───────────────── */
/* Other modules can access these queues      */
extern struct k_msgq sensor_queue;
extern struct k_msgq crypto_queue;

/* ─── Functions ──────────────────────────── */
#include <stdbool.h>

void start_tasks(bool sensor_ready);

#endif