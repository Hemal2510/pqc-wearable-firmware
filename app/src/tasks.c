#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/drivers/gpio.h>
#include <string.h>

#include "tasks.h"
#include "sensor_manager.h"
#include "crypto_manager.h"
#include <zephyr/sys/byteorder.h>
#include "interrupt_manager.h"
#include "gpio_manager.h"
#include "ble_manager.h"

LOG_MODULE_REGISTER(tasks_module, LOG_LEVEL_INF);

/*
 * HW_TEST_MODE: 1 = fake sensor thread (no MAX30102), 0 = real sensor.
 * BLE_SEND_ENABLED: 1 = send real packets over BLE, 0 = skip the send.
 * The server public key comes from the laptop over BLE (RX characteristic)
 * and is pinned on first use (see crypto_manager_set_server_pk).
 */
#define HW_TEST_MODE     0
#define BLE_SEND_ENABLED 1

#if HW_TEST_MODE
#define SENSOR_ENTRY fake_sensor_task
#else
#define SENSOR_ENTRY sensor_task
#endif

/* Wire size = fixed fields (1171) + signature area. Fails the BUILD if padding sneaks in. */
BUILD_ASSERT(sizeof(crypto_packet_t) == 1171 + WC_MLDSA_65_SIG_SIZE,
             "crypto_packet_t must be packed (no padding)");

/* ─── Stack Sizes ────────────────────────── */
#define SENSOR_STACK_SIZE    4096
#define CRYPTO_STACK_SIZE    32768
#define BLE_STACK_SIZE       8192
#define TIME_SYNC_STACK_SIZE 1024

/* ─── Thread Priorities ──────────────────── */
#define SENSOR_PRIORITY    3
#define CRYPTO_PRIORITY    4
#define BLE_PRIORITY       5
#define TIME_SYNC_PRIORITY 6

/* ─── Message Queues ─────────────────────── */
K_MSGQ_DEFINE(sensor_queue, sizeof(sensor_data_t), 4, 4);
K_MSGQ_DEFINE(crypto_queue, sizeof(crypto_packet_t), 2, 4);

/* ─── Thread Stacks ──────────────────────── */
K_THREAD_STACK_DEFINE(sensor_stack, SENSOR_STACK_SIZE);
K_THREAD_STACK_DEFINE(crypto_stack, CRYPTO_STACK_SIZE);
K_THREAD_STACK_DEFINE(ble_stack, BLE_STACK_SIZE);
K_THREAD_STACK_DEFINE(time_sync_stack, TIME_SYNC_STACK_SIZE);

static struct k_thread sensor_thread;
static struct k_thread crypto_thread;
static struct k_thread ble_thread;
static struct k_thread time_sync_thread;

/* ─── Server public key received from the laptop ───
 * The BLE RX callback only copies it here (runs in BT context, must be fast).
 * ble_task applies it (that may write flash, so it must not run in BT context). */
static uint8_t  rx_pk[WC_ML_KEM_768_PUBLIC_KEY_SIZE];
static atomic_t rx_pk_pending = ATOMIC_INIT(0);

static void on_ble_rx(const uint8_t *data, uint16_t len)
{
    if (len != sizeof(rx_pk))
    {
        LOG_WRN("BLE RX message of %u bytes ignored (expected %u)",
                len, (unsigned)sizeof(rx_pk));
        return;
    }

    if (atomic_get(&rx_pk_pending))
    {
        return; /* previous key not applied yet */
    }

    memcpy(rx_pk, data, len);
    atomic_set(&rx_pk_pending, 1);
}

/* ─── Re-pair button ───────────────────────
 * Hold Button 1 while resetting the board to clear the pinned server key. */
#if DT_NODE_HAS_STATUS(DT_ALIAS(sw0), okay)
static const struct gpio_dt_spec btn1 = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
#endif

/* ---- Status LEDs (nRF5340-DK LED3 / LED4) ----------------------------
 * LED3 : solid        = laptop connected and subscribed
 * LED4 : off          = no finger on the sensor
 *        slow blink   = finger on, measuring (warming up / weak signal)
 *        fast blink   = valid readings are being encrypted and sent
 */
#if DT_NODE_HAS_STATUS(DT_ALIAS(led2), okay) && DT_NODE_HAS_STATUS(DT_ALIAS(led3), okay)
#define STATUS_LEDS 1
static const struct gpio_dt_spec led_link    = GPIO_DT_SPEC_GET(DT_ALIAS(led2), gpios);
static const struct gpio_dt_spec led_reading = GPIO_DT_SPEC_GET(DT_ALIAS(led3), gpios);
#endif

#define STATE_NO_FINGER 0
#define STATE_MEASURING 1
#define STATE_VALID     2

static atomic_t sensor_state = ATOMIC_INIT(STATE_NO_FINGER);

#define LED_STACK_SIZE 1024
#define LED_PRIORITY   7

K_THREAD_STACK_DEFINE(led_stack, LED_STACK_SIZE);
static struct k_thread led_thread;

static void led_task(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

#ifdef STATUS_LEDS
    if (!gpio_is_ready_dt(&led_link) || !gpio_is_ready_dt(&led_reading))
    {
        LOG_WRN("Status LEDs not ready");
        return;
    }

    gpio_pin_configure_dt(&led_link, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led_reading, GPIO_OUTPUT_INACTIVE);

    uint32_t tick = 0;   /* 100 ms per tick */

    while (1)
    {
        gpio_pin_set_dt(&led_link, ble_manager_is_ready() ? 1 : 0);

        switch ((int)atomic_get(&sensor_state))
        {
        case STATE_VALID:       /* fast blink: 200 ms on / 200 ms off */
            gpio_pin_set_dt(&led_reading, (tick % 4) < 2);
            break;
        case STATE_MEASURING:   /* slow blink: 0.5 s on / 0.5 s off */
            gpio_pin_set_dt(&led_reading, (tick % 10) < 5);
            break;
        default:
            gpio_pin_set_dt(&led_reading, 0);
            break;
        }

        tick++;
        k_msleep(100);
    }
#endif
}static void check_repair_button(void)
{
#if DT_NODE_HAS_STATUS(DT_ALIAS(sw0), okay)
    if (!gpio_is_ready_dt(&btn1) ||
        gpio_pin_configure_dt(&btn1, GPIO_INPUT) != 0)
    {
        return;
    }

    if (gpio_pin_get_dt(&btn1) > 0)
    {
        LOG_WRN("Button 1 held at boot: clearing server pairing");
        crypto_manager_unpair();
    }
#endif
}

#if !HW_TEST_MODE
/*
 * ─── Thread 1: Sensor Task ───────────────
 * Waits for MAX30102 interrupt, reads sensor data, pushes to sensor_queue.
 */
static void sensor_task(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    /* INT pin not wired: the sensor is polled */
    int64_t last_push = 0;

    LOG_INF("Sensor task started");
    /* (INT interrupt not used) */

    while (1)
    {
        k_msleep(20);

        sensor_data_t data = sensor_manager_read();

        /* status LEDs follow what the sensor is doing */
        {
            sensor_debug_t dbg;

            sensor_manager_get_debug(&dbg);
            atomic_set(&sensor_state,
                       data.valid ? STATE_VALID
                                  : (dbg.finger ? STATE_MEASURING : STATE_NO_FINGER));
        }

        if (!data.valid)
        {
            /* no valid reading yet: stay quiet */
            continue;
        }

        /* Signing + BLE take about 1 s per packet: one packet every 2 s is plenty */
        if (k_uptime_get() - last_push < 2000)
        {
            continue;
        }
        last_push = k_uptime_get();

        LOG_INF("Sensor: HR=%d SpO2=%d", data.heart_rate, data.spo2);

        if (k_msgq_put(&sensor_queue, &data, K_NO_WAIT) < 0)
        {
            LOG_WRN("Sensor queue full, dropping sample");
        }
    }
}
#endif /* !HW_TEST_MODE */

#if HW_TEST_MODE
/* Fake sensor: slowly changing values so you can see live data on the laptop. */
static void fake_sensor_task(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    LOG_INF("[TEST] fake sensor started");

    uint32_t n = 0;

    while (1)
    {
        sensor_data_t data;

        memset(&data, 0, sizeof(data));
        data.valid      = 1;
        data.heart_rate = 70 + (n % 10);
        data.spo2       = 96 + (n % 4);
        data.raw_ir     = 50000 + n;

        k_msgq_put(&sensor_queue, &data, K_NO_WAIT);
        LOG_INF("[TEST] fake sample pushed (HR=%u SpO2=%u)",
                (unsigned)data.heart_rate, (unsigned)data.spo2);

        n++;
        k_sleep(K_SECONDS(5));
    }
}
#endif /* HW_TEST_MODE */

/*
 * ─── Thread 2: Crypto Task ───────────────
 * Waits for sensor data, encrypts (ML-KEM + ChaCha20-Poly1305), signs (ML-DSA).
 * Nothing is encrypted while no laptop is subscribed or the watch is not paired.
 */
static void crypto_task(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    sensor_data_t   data;
    crypto_packet_t packet;

    LOG_INF("Crypto task started");

    while (1)
    {
        k_msgq_get(&sensor_queue, &data, K_FOREVER);

        if (!ble_manager_is_ready() || !crypto_manager_has_server_pk())
        {
            LOG_INF("No subscribed laptop or not paired: sample skipped");
            continue;
        }

        LOG_INF("Encrypting sensor data...");

        int ret = crypto_manager_encrypt_sensor_data(&data, &packet);
        if (ret < 0)
        {
            LOG_ERR("Encryption failed: %d", ret);
            continue;
        }

        ret = crypto_manager_sign_packet(&packet);
        if (ret < 0)
        {
            LOG_ERR("Signing failed: %d", ret);
            continue;
        }

        LOG_INF("Packet encrypted and signed (seq=%u)", packet.seq_number);

        if (k_msgq_put(&crypto_queue, &packet, K_NO_WAIT) < 0)
        {
            LOG_WRN("Crypto queue full, dropping packet");
        }
    }
}

/*
 * ─── Thread 3: BLE Task ──────────────────
 * - applies a newly received laptop key (trust on first use)
 * - sends the watch's ML-DSA public key once per connection ("DPK\0" + key)
 * - sends each encrypted and signed packet
 */
static void ble_task(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    static crypto_packet_t packet;   /* static: keep 4.5 KB off the stack */
    static uint8_t dpk_msg[8 + WC_MLDSA_65_PUB_KEY_SIZE];
    bool dpk_sent = false;
    uint32_t announced_generation = 0;

    LOG_INF("BLE task started");

    while (1)
    {
        /* Wake every 200 ms so a newly received server key gets applied promptly */
        int got = k_msgq_get(&crypto_queue, &packet, K_MSEC(200));

        if (atomic_get(&rx_pk_pending))
        {
            int r = crypto_manager_set_server_pk(rx_pk, sizeof(rx_pk));
            if (r == 0)
            {
                LOG_INF("Laptop public key accepted");
            }
            else
            {
                LOG_WRN("Laptop public key refused (ret=%d)", r);
            }
            atomic_set(&rx_pk_pending, 0);
        }

        /* Once per connection: send the watch's ML-DSA public key */
        uint32_t generation = ble_manager_connection_generation();
        if (!ble_manager_is_ready())
        {
            dpk_sent = false;
        }
        else if (!dpk_sent || announced_generation != generation)
        {
            dpk_sent = false;
            size_t l = sizeof(dpk_msg) - 8;

            memcpy(dpk_msg, "DPK\0", 4);
            sys_put_le32(crypto_manager_device_id(), dpk_msg + 4);
            crypto_manager_get_mldsa_public_key(dpk_msg + 8, &l);

            if (l == WC_MLDSA_65_PUB_KEY_SIZE &&
                ble_manager_send_data(dpk_msg, 8 + l) == 0)
            {
                LOG_INF("Watch ML-DSA public key sent (%u B)", (unsigned)l);
                dpk_sent = true;
                announced_generation = generation;
            }
        }

        if (got != 0)
        {
            continue;
        }

#if BLE_SEND_ENABLED
        if (!ble_manager_is_ready() || !dpk_sent ||
            announced_generation != ble_manager_connection_generation())
        {
            LOG_WRN("BLE identity not announced, packet dropped (seq=%u)",
                    packet.seq_number);
            continue;
        }

        int ret = ble_manager_send_data((const uint8_t *)&packet,
                                        sizeof(packet));
        if (ret < 0)
        {
            LOG_ERR("BLE send failed (%d)", ret);
        }
        else
        {
            LOG_INF("Packet sent (seq=%u, %u bytes)",
                    packet.seq_number, (unsigned)sizeof(packet));
            gpio_led_toggle();
        }
#else
        LOG_INF("[TEST] packet ready (seq=%u), BLE skipped",
                packet.seq_number);
        gpio_led_toggle();
#endif
    }
}

/*
 * ─── Thread 4: Time Sync Task ────────────
 * Placeholder for multi-device timestamp sync.
 */
static void time_sync_task(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    LOG_INF("Time sync task started");

    while (1)
    {
        k_sleep(K_SECONDS(60));
        LOG_INF("Time sync placeholder");
    }
}

/* ─── Start All Tasks ────────────────────── */
void start_tasks(void)
{
    LOG_INF("Starting all tasks...");
    LOG_INF("crypto_packet_t = %u bytes (sig area %u)",
            (unsigned)sizeof(crypto_packet_t),
            (unsigned)WC_MLDSA_65_SIG_SIZE);

    check_repair_button();

    ble_manager_register_rx_cb(on_ble_rx);

    k_thread_create(&sensor_thread, sensor_stack,
                    K_THREAD_STACK_SIZEOF(sensor_stack),
                    SENSOR_ENTRY, NULL, NULL, NULL,
                    SENSOR_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&sensor_thread, "sensor_task");

    k_thread_create(&crypto_thread, crypto_stack,
                    K_THREAD_STACK_SIZEOF(crypto_stack),
                    crypto_task, NULL, NULL, NULL,
                    CRYPTO_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&crypto_thread, "crypto_task");

    k_thread_create(&ble_thread, ble_stack,
                    K_THREAD_STACK_SIZEOF(ble_stack),
                    ble_task, NULL, NULL, NULL,
                    BLE_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&ble_thread, "ble_task");

    k_thread_create(&time_sync_thread, time_sync_stack,
                    K_THREAD_STACK_SIZEOF(time_sync_stack),
                    time_sync_task, NULL, NULL, NULL,
                    TIME_SYNC_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&time_sync_thread, "time_sync_task");

    k_thread_create(&led_thread, led_stack,
                    K_THREAD_STACK_SIZEOF(led_stack),
                    led_task, NULL, NULL, NULL,
                    LED_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&led_thread, "led_task");

    LOG_INF("All tasks started");
}
