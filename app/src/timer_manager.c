#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(timer_manager, LOG_LEVEL_INF);

/* Timer Expiry Callback */
static void timer_expiry(struct k_timer *timer)
{
    LOG_DBG("Timer expired!");
}

/* Timer Stop Callback */
static void timer_stop(struct k_timer *timer)
{
    LOG_INF("Timer stopped!");
}

/* Create Timer */
K_TIMER_DEFINE(my_timer,
               timer_expiry,
               timer_stop);

void timer_manager_init(void)
{
    LOG_INF("Starting timer...");

    k_timer_start(&my_timer,
                  K_SECONDS(2),
                  K_SECONDS(2));
}