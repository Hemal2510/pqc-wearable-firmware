#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "tasks.h"

LOG_MODULE_REGISTER(tasks_module, LOG_LEVEL_INF);


/* Thread stacks */

K_THREAD_STACK_DEFINE(thread1_stack, 1024);
K_THREAD_STACK_DEFINE(thread2_stack, 1024);

/* Thread control blocks */

static struct k_thread thread1_data;
static struct k_thread thread2_data;

/* Thread functions */

void thread1_function(void *arg1, void *arg2, void *arg3)
{
    while (1)
    {
        LOG_INF("Thread 1 running");
        k_sleep(K_SECONDS(2));
    }
}

void thread2_function(void *arg1, void *arg2, void *arg3)
{
    while (1)
    {
        LOG_INF("Thread 2 running");
        k_sleep(K_SECONDS(5));
    }
}

void start_tasks(void)
{
    k_thread_create(
        &thread1_data,
        thread1_stack,
        K_THREAD_STACK_SIZEOF(thread1_stack),
        thread1_function,
        NULL, NULL, NULL,
        5,
        0,
        K_NO_WAIT
    );

    k_thread_create(
        &thread2_data,
        thread2_stack,
        K_THREAD_STACK_SIZEOF(thread2_stack),
        thread2_function,
        NULL, NULL, NULL,
        5,
        0,
        K_NO_WAIT
    );
}