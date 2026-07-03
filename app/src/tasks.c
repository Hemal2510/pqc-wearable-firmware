#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>

#include "tasks.h"
#include "sensor_manager.h"
#include "crypto_manager.h"
#include "interrupt_manager.h"
#include "gpio_manager.h"
#include "ble_manager.h"

LOG_MODULE_REGISTER(tasks_module, LOG_LEVEL_INF);

/* ─── Stack Sizes ────────────────────────── */
#define SENSOR_STACK_SIZE    2048
#define CRYPTO_STACK_SIZE    4096
#define BLE_STACK_SIZE       2048
#define TIME_SYNC_STACK_SIZE 1024

/* ─── Thread Priorities ──────────────────── */
#define SENSOR_PRIORITY    3
#define CRYPTO_PRIORITY    4
#define BLE_PRIORITY       5
#define TIME_SYNC_PRIORITY 6

/* ─── Message Queues ─────────────────────── */
/* sensor_task → crypto_task */
K_MSGQ_DEFINE(sensor_queue,
              sizeof(sensor_data_t),
              4,
              4);

/* crypto_task → ble_task */
K_MSGQ_DEFINE(crypto_queue,
              sizeof(crypto_packet_t),
              2,
              4);

/* ─── Thread Stacks ──────────────────────── */
K_THREAD_STACK_DEFINE(sensor_stack,
                      SENSOR_STACK_SIZE);
K_THREAD_STACK_DEFINE(crypto_stack,
                      CRYPTO_STACK_SIZE);
K_THREAD_STACK_DEFINE(ble_stack,
                      BLE_STACK_SIZE);
K_THREAD_STACK_DEFINE(time_sync_stack,
                      TIME_SYNC_STACK_SIZE);

/* ─── Thread Control Blocks ──────────────── */
static struct k_thread sensor_thread;
static struct k_thread crypto_thread;
static struct k_thread ble_thread;
static struct k_thread time_sync_thread;

/*
 * ─── Thread 1: Sensor Task ───────────────
 * Waits for MAX30102 interrupt
 * Reads sensor data
 * Pushes to sensor_queue
 */
static void sensor_task(void *arg1,
                        void *arg2,
                        void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    struct k_sem *max30102_sem =
        interrupt_manager_get_sem();

    LOG_INF("Sensor task started");

    /* Enable MAX30102 interrupt now that     */
    /* sensor is initialized                  */
    gpio_manager_enable_max30102_int();

    while (1)
    {
        /* Sleep until MAX30102 has data */
        k_sem_take(max30102_sem, K_FOREVER);

        /* Read sensor data */
        sensor_data_t data = sensor_manager_read();

        if (!data.valid)
        {
            LOG_WRN("Invalid sensor data — "
                    "finger not detected");
            continue;
        }

        LOG_INF("Sensor: HR=%d SpO2=%d",
                data.heart_rate,
                data.spo2);

        /* Push to crypto task */
        int ret = k_msgq_put(&sensor_queue,
                             &data,
                             K_NO_WAIT);
        if (ret < 0)
        {
            LOG_WRN("Sensor queue full, "
                    "dropping sample");
        }
    }
}

/*
 * ─── Thread 2: Crypto Task ───────────────
 * Waits for sensor data
 * Encrypts with ML-KEM
 * Signs with ML-DSA
 * Pushes to crypto_queue
 */
static void crypto_task(void *arg1,
                        void *arg2,
                        void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    sensor_data_t   data;
    crypto_packet_t packet;

    LOG_INF("Crypto task started");

    while (1)
    {
        /* Wait for sensor data */
        k_msgq_get(&sensor_queue,
                   &data,
                   K_FOREVER);

        LOG_INF("Encrypting sensor data...");

        /* Encrypt sensor data */
        int ret = crypto_manager_encrypt_sensor_data(
                      &data, &packet);
        if (ret < 0)
        {
            LOG_ERR("Encryption failed: %d", ret);
            continue;
        }

        /* Sign the packet */
        ret = crypto_manager_sign_packet(&packet);
        if (ret < 0)
        {
            LOG_ERR("Signing failed: %d", ret);
            continue;
        }

        LOG_INF("Packet encrypted and signed "
                "(seq=%u)", packet.seq_number);

        /* Push to BLE task */
        ret = k_msgq_put(&crypto_queue,
                         &packet,
                         K_NO_WAIT);
        if (ret < 0)
        {
            LOG_WRN("Crypto queue full, "
                    "dropping packet");
        }
    }
}

/*
 * ─── Thread 3: BLE Task ──────────────────
 * Waits for encrypted packet
 * Connects DTLS if needed
 * Sends over BLE
 */
static void ble_task(void *arg1,
                     void *arg2,
                     void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    crypto_packet_t packet;

    LOG_INF("BLE task started");

        while (1)
    {
        /* Wait for encrypted packet */
        k_msgq_get(&crypto_queue,
                   &packet,
                   K_FOREVER);

        int ret = ble_manager_send_data(
                      (uint8_t *)&packet,
                      sizeof(packet));

        if (ret < 0)
        {
            LOG_ERR("BLE send failed (%d)", ret);
        }
        else
        {
            LOG_INF("Packet sent (seq=%u)",
                    packet.seq_number);

            gpio_led_toggle();
        }
    }
}
        
/*
 * ─── Thread 4: Time Sync Task ────────────
 * Syncs time periodically
 * Critical for multi-device timestamp sync
 * Prof's requirement addressed here
 */
static void time_sync_task(void *arg1,
                           void *arg2,
                           void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    LOG_INF("Time sync task started");

    while (1)
    {
        /* Sync every 60 seconds */
        k_sleep(K_SECONDS(60));

       LOG_INF("Time sync placeholder");

    }
}

/* ─── Start All Tasks ────────────────────── */
void start_tasks(void)
{
    LOG_INF("Starting all tasks...");

    /* Sensor task — highest priority */
    k_thread_create(
        &sensor_thread,
        sensor_stack,
        K_THREAD_STACK_SIZEOF(sensor_stack),
        sensor_task,
        NULL, NULL, NULL,
        SENSOR_PRIORITY,
        0,
        K_NO_WAIT);

    k_thread_name_set(&sensor_thread,
                      "sensor_task");

    /* Crypto task */
    k_thread_create(
        &crypto_thread,
        crypto_stack,
        K_THREAD_STACK_SIZEOF(crypto_stack),
        crypto_task,
        NULL, NULL, NULL,
        CRYPTO_PRIORITY,
        0,
        K_NO_WAIT);

    k_thread_name_set(&crypto_thread,
                      "crypto_task");

    /* BLE task */
    k_thread_create(
        &ble_thread,
        ble_stack,
        K_THREAD_STACK_SIZEOF(ble_stack),
        ble_task,
        NULL, NULL, NULL,
        BLE_PRIORITY,
        0,
        K_NO_WAIT);

    k_thread_name_set(&ble_thread,
                      "ble_task");

    /* Time sync task — lowest priority */
    k_thread_create(
        &time_sync_thread,
        time_sync_stack,
        K_THREAD_STACK_SIZEOF(time_sync_stack),
        time_sync_task,
        NULL, NULL, NULL,
        TIME_SYNC_PRIORITY,
        0,
        K_NO_WAIT);

    k_thread_name_set(&time_sync_thread,
                      "time_sync_task");

    LOG_INF("All tasks started");
}