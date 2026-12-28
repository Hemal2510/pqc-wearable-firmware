#include "ble_manager.h"
#include "measurement_gpio.h"

#include <string.h>
#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/atomic.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/bluetooth/att.h>

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(ble_manager, LOG_LEVEL_INF);

/* ─── Message framing over GATT ────────────
 * Every notification / write is: [msg_id][chunk_idx][chunk_total][payload...]
 * Chunks of one message must arrive in order (GATT guarantees this).
 */
#define CHUNK_HDR        3
#define CHUNK_BUF_SIZE   250   /* >= max ATT payload (247 - 3) */

/* ─── Custom UUIDs ───────────────────────── */
#define BT_UUID_PQC_SERVICE_VAL \
    BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, \
                       0x1234, 0x56789abcdef0)

#define BT_UUID_PQC_TX_VAL \
    BT_UUID_128_ENCODE(0x12345679, 0x1234, 0x5678, \
                       0x1234, 0x56789abcdef0)

#define BT_UUID_PQC_RX_VAL \
    BT_UUID_128_ENCODE(0x1234567A, 0x1234, 0x5678, \
                       0x1234, 0x56789abcdef0)

#define BLE_SELFTEST           0                      

static struct bt_uuid_128 pqc_service_uuid =
    BT_UUID_INIT_128(BT_UUID_PQC_SERVICE_VAL);

static struct bt_uuid_128 pqc_tx_uuid =
    BT_UUID_INIT_128(BT_UUID_PQC_TX_VAL);

static struct bt_uuid_128 pqc_rx_uuid =
    BT_UUID_INIT_128(BT_UUID_PQC_RX_VAL);

/* ─── Advertising Data ───────────────────── */
/* Name goes in the advertising packet, the 128-bit UUID in the scan response */
static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS,
                  (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA(BT_DATA_NAME_COMPLETE,
            CONFIG_BT_DEVICE_NAME,
            sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static const struct bt_data sd[] = {
    BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_PQC_SERVICE_VAL),
};

/* ─── State ──────────────────────────────── */
static struct bt_conn *current_conn;
static struct k_spinlock connection_lock;

static struct bt_conn *ref_current_connection(void)
{
    k_spinlock_key_t key = k_spin_lock(&connection_lock);
    struct bt_conn *conn = current_conn ? bt_conn_ref(current_conn) : NULL;
    k_spin_unlock(&connection_lock, key);
    return conn;
}
static atomic_t connection_generation;
static void (*state_callback)(void);

void ble_manager_register_state_cb(void (*cb)(void))
{
    state_callback = cb;
}

uint32_t ble_manager_connection_generation(void)
{
    return (uint32_t)atomic_get(&connection_generation);
}

static void signal_state_change(void)
{
    if (state_callback != NULL) {
        state_callback();
    }
}
static ble_rx_cb_t     rx_callback  = NULL;

static K_MUTEX_DEFINE(tx_mutex);
#ifdef CONFIG_WEARABLE_BLE_COMPLETION_RETRY
static K_SEM_DEFINE(tx_completed, 0, 1);

static void on_notification_complete(struct bt_conn *conn, void *user_data)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(user_data);
    k_sem_give(&tx_completed);
}
#endif
static uint8_t  tx_msg_id;
static uint8_t  chunk_buf[CHUNK_BUF_SIZE];
static uint8_t  test_buf[BLE_MAX_PACKET_SIZE];

/* RX reassembly */
static uint8_t  rx_buf[BLE_MAX_PACKET_SIZE];
static uint16_t rx_len;
static int      rx_id = -1;
static uint8_t  rx_total;
static uint8_t  rx_next;

static void rx_reset(void)
{
    rx_id = -1;
    rx_len = 0;
    rx_total = 0;
    rx_next = 0;
}

/* GATT attribute layout (index into pqc_service.attrs):
 * 0 = primary service
 * 1 = TX characteristic declaration
 * 2 = TX characteristic VALUE  <-- notify on this one
 * 3 = TX CCC
 * 4 = RX characteristic declaration
 * 5 = RX characteristic value
 */
#define TX_VALUE_ATTR_IDX  2

/* ─── CCC changed ────────────────────────── */
static void tx_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
    ARG_UNUSED(attr);
    signal_state_change();
    LOG_INF("TX notifications %s",
            (value == BT_GATT_CCC_NOTIFY) ? "ENABLED" : "disabled");
}

/* ─── RX Write Callback ──────────────────── */
static ssize_t on_rx_write(struct bt_conn *conn,
                           const struct bt_gatt_attr *attr,
                           const void *buf,
                           uint16_t len,
                           uint16_t offset,
                           uint8_t flags)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(attr);
    ARG_UNUSED(flags);

    if (offset != 0) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }
    if (len < CHUNK_HDR) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
    }

    const uint8_t *p = (const uint8_t *)buf;
    uint8_t id    = p[0];
    uint8_t idx   = p[1];
    uint8_t total = p[2];
    uint16_t payload = len - CHUNK_HDR;

    if (total == 0) {
        return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
    }

    if (idx == 0) {                    /* start of a new message */
        rx_reset();
        rx_id = id;
        rx_total = total;
    }

    if (rx_id != id || rx_total != total || rx_next != idx) {
        LOG_WRN("RX chunk out of sequence (id=%u idx=%u total=%u, expected idx=%u)",
                id, idx, total, rx_next);
        rx_reset();
        return len;                    /* drop, don't error the link */
    }

    if ((uint32_t)rx_len + payload > sizeof(rx_buf)) {
        LOG_ERR("RX message too large");
        rx_reset();
        return BT_GATT_ERR(BT_ATT_ERR_INSUFFICIENT_RESOURCES);
    }

    memcpy(&rx_buf[rx_len], &p[CHUNK_HDR], payload);
    rx_len += payload;
    rx_next++;

    if (rx_next == rx_total) {
        LOG_INF("BLE RX msg: %u bytes, crc32=0x%08x",
                rx_len, crc32_ieee(rx_buf, rx_len));
        if (rx_callback != NULL) {
            rx_callback(rx_buf, rx_len);
        }
        rx_reset();
    }

    return len;
}

/* ─── GATT Service ───────────────────────── */
BT_GATT_SERVICE_DEFINE(
    pqc_service,

    BT_GATT_PRIMARY_SERVICE(&pqc_service_uuid),

    /* TX Characteristic — notify to client */
    BT_GATT_CHARACTERISTIC(
        &pqc_tx_uuid.uuid,
        BT_GATT_CHRC_NOTIFY,
        BT_GATT_PERM_NONE,
        NULL,
        NULL,
        NULL),

    BT_GATT_CCC(tx_ccc_changed,
        BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

    /* RX Characteristic — write from client */
    BT_GATT_CHARACTERISTIC(
        &pqc_rx_uuid.uuid,
        BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
        BT_GATT_PERM_WRITE,
        NULL,
        on_rx_write,
        NULL)
);

/* ─── MTU callback ───────────────────────── */
static void on_mtu_updated(struct bt_conn *conn, uint16_t tx, uint16_t rx)
{
    ARG_UNUSED(conn);
    LOG_INF("ATT MTU updated: tx=%u rx=%u", tx, rx);
}

static struct bt_gatt_cb gatt_callbacks = {
    .att_mtu_updated = on_mtu_updated,
};

/* ─── Advertising helper ─────────────────── */
static int start_advertising(void)
{
    measurement_gpio_set(MEASUREMENT_ADVERTISING, true);
    const struct bt_le_adv_param *params = IS_ENABLED(CONFIG_WEARABLE_SLOW_ADVERTISING)
        ? BT_LE_ADV_PARAM(BT_LE_ADV_OPT_CONNECTABLE, 800, 1200, NULL) : BT_LE_ADV_CONN;
    int err = bt_le_adv_start(params,
                              ad, ARRAY_SIZE(ad),
                              sd, ARRAY_SIZE(sd));
    if (err && err != -EALREADY) {
        measurement_gpio_set(MEASUREMENT_ADVERTISING, false);
    }
    return err;
}

/* ─── Connection Callbacks ───────────────── */
static void on_connected(struct bt_conn *conn, uint8_t err)
{
    if (err)
    {
        LOG_ERR("Connection failed (%d)", err);
        return;
    }

    measurement_gpio_set(MEASUREMENT_ADVERTISING, false);
    measurement_gpio_set(MEASUREMENT_CONNECTED, true);
    k_spinlock_key_t key = k_spin_lock(&connection_lock);
    current_conn = bt_conn_ref(conn);
    k_spin_unlock(&connection_lock, key);
    rx_reset();
    atomic_inc(&connection_generation);
    signal_state_change();
    LOG_INF("BLE Connected");
#ifdef CONFIG_WEARABLE_BLE_PREFER_2M
    int phy_ret = bt_conn_le_phy_update(conn, BT_CONN_LE_PHY_PARAM_2M);
    if (phy_ret) {
        LOG_INF("2M PHY request unavailable (%d)", phy_ret);
    }
#endif
    if (IS_ENABLED(CONFIG_WEARABLE_LOW_DUTY_LINK)) {
        int ret = bt_conn_le_param_update(conn, BT_LE_CONN_PARAM(48, 80, 4, 500));
        if (ret) {
            LOG_WRN("Low-duty link parameter request failed (%d)", ret);
        }
    }
}

static void on_disconnected(struct bt_conn *conn,
                            uint8_t reason)
{
    ARG_UNUSED(conn);

    measurement_gpio_set(MEASUREMENT_CONNECTED, false);
#ifdef CONFIG_WEARABLE_BLE_COMPLETION_RETRY
    k_sem_give(&tx_completed);
#endif
    LOG_INF("BLE Disconnected (reason %d)", reason);

    k_spinlock_key_t key = k_spin_lock(&connection_lock);
    struct bt_conn *released = current_conn;
    current_conn = NULL;
    k_spin_unlock(&connection_lock, key);
    if (released) {
        bt_conn_unref(released);
    }
    rx_reset();
    signal_state_change();
}

/* Called once the connection object is fully released: safe to advertise again */
static void on_recycled(void)
{
    int err = start_advertising();
    if (err && err != -EALREADY) {
        LOG_ERR("Advertising restart failed (%d)", err);
    }
}

static void on_link_parameters(struct bt_conn *conn, uint16_t interval,
                               uint16_t latency, uint16_t timeout)
{
    ARG_UNUSED(conn);
    LOG_INF("BLE link interval=%u latency=%u timeout=%u", interval, latency, timeout);
}

#if defined(CONFIG_BT_USER_PHY_UPDATE)
static void on_phy_update(struct bt_conn *conn, struct bt_conn_le_phy_info *info)
{
    ARG_UNUSED(conn);
    LOG_INF("BLE PHY tx=%u rx=%u", info->tx_phy, info->rx_phy);
}
#endif

#if defined(CONFIG_BT_USER_DATA_LEN_UPDATE)
static void on_data_length(struct bt_conn *conn, struct bt_conn_le_data_len_info *info)
{
    ARG_UNUSED(conn);
    LOG_INF("BLE data length tx=%u rx=%u", info->tx_max_len, info->rx_max_len);
}
#endif

BT_CONN_CB_DEFINE(conn_callbacks) = {
    .connected    = on_connected,
    .disconnected = on_disconnected,
    .recycled     = on_recycled,
    .le_param_updated = on_link_parameters,
#if defined(CONFIG_BT_USER_PHY_UPDATE)
    .le_phy_updated = on_phy_update,
#endif
#if defined(CONFIG_BT_USER_DATA_LEN_UPDATE)
    .le_data_len_updated = on_data_length,
#endif
};

/* ─── Init ───────────────────────────────── */
int ble_manager_init(void)
{
    int err;

    LOG_INF("Initializing BLE...");

    err = bt_enable(NULL);
    if (err)
    {
        LOG_ERR("BLE enable failed (%d)", err);
        return err;
    }

    bt_gatt_cb_register(&gatt_callbacks);

    err = start_advertising();
    if (err)
    {
        LOG_ERR("Advertising failed (%d)", err);
        return err;
    }

    LOG_INF("BLE initialized, advertising as \"%s\"", CONFIG_BT_DEVICE_NAME);
    return 0;
}

/* ─── Status helpers ─────────────────────── */
bool ble_manager_is_connected(void)
{
    k_spinlock_key_t key = k_spin_lock(&connection_lock);
    bool connected = current_conn != NULL;
    k_spin_unlock(&connection_lock, key);
    return connected;
}

bool ble_manager_is_ready(void)
{
    struct bt_conn *conn = ref_current_connection();
    if (conn == NULL) {
        return false;
    }
    bool ready = bt_gatt_is_subscribed(conn, &pqc_service.attrs[TX_VALUE_ATTR_IDX],
                                       BT_GATT_CCC_NOTIFY);
    bt_conn_unref(conn);
    return ready;
}

/* ─── Send Data (chunked) ────────────────── */
int ble_manager_send_data(const uint8_t *data,
                          uint16_t       len)
{
    if (len == 0 || len > BLE_MAX_PACKET_SIZE)
    {
        LOG_ERR("Bad message size: %d", len);
        return -EMSGSIZE;
    }

    k_mutex_lock(&tx_mutex, K_FOREVER);
    struct bt_conn *conn = ref_current_connection();
    int ret = 0;
    if (conn == NULL) {
        ret = -ENOTCONN;
        goto out;
    }
    if (!bt_gatt_is_subscribed(conn, &pqc_service.attrs[TX_VALUE_ATTR_IDX],
                               BT_GATT_CCC_NOTIFY)) {
        ret = -EACCES;
        goto out;
    }
    uint16_t mtu = bt_gatt_get_mtu(conn);
    uint32_t retry_ms = 5;
    if (IS_ENABLED(CONFIG_WEARABLE_BLE_PACED_RETRY)) {
        struct bt_conn_info info;
        if (bt_conn_get_info(conn, &info) == 0 && info.type == BT_CONN_TYPE_LE) {
            retry_ms = MAX(5U, DIV_ROUND_UP(info.le.interval * 1250U, 1000U));
        }
    }
    uint16_t payload = (mtu > 3 + CHUNK_HDR) ? (mtu - 3 - CHUNK_HDR) : 0;

    if (payload > CHUNK_BUF_SIZE - CHUNK_HDR) {
        payload = CHUNK_BUF_SIZE - CHUNK_HDR;
    }
    if (payload == 0) {
        ret = -EMSGSIZE;
        goto out;
    }

    uint16_t total = (len + payload - 1) / payload;
    if (total > 255) {
        ret = -EMSGSIZE;
        goto out;
    }

    tx_msg_id++;
    uint32_t generation = ble_manager_connection_generation();
    const bool bounded_retry = IS_ENABLED(CONFIG_WEARABLE_BLE_PACED_RETRY) ||
                               IS_ENABLED(CONFIG_WEARABLE_BLE_COMPLETION_RETRY);
#ifdef CONFIG_WEARABLE_BLE_COMPLETION_RETRY
    k_sem_reset(&tx_completed);
#endif

    for (uint16_t i = 0; i < total; i++)
    {
        uint16_t off = i * payload;
        uint16_t n = MIN(payload, (uint16_t)(len - off));

        chunk_buf[0] = tx_msg_id;
        chunk_buf[1] = (uint8_t)i;
        chunk_buf[2] = (uint8_t)total;
        memcpy(&chunk_buf[CHUNK_HDR], &data[off], n);

        int tries = 0;
        int64_t retry_end = bounded_retry ? k_uptime_get() + 2000 : 0;
        do {
            if (generation != ble_manager_connection_generation() || !ble_manager_is_connected()) {
                ret = -ENOTCONN;
                break;
            }
#ifdef CONFIG_WEARABLE_BLE_COMPLETION_RETRY
            struct bt_gatt_notify_params notify = {
                .attr = &pqc_service.attrs[TX_VALUE_ATTR_IDX],
                .data = chunk_buf,
                .len = n + CHUNK_HDR,
                .func = on_notification_complete,
            };
            ret = bt_gatt_notify_cb(conn, &notify);
#else
            ret = bt_gatt_notify(conn,
                                 &pqc_service.attrs[TX_VALUE_ATTR_IDX],
                                 chunk_buf,
                                 n + CHUNK_HDR);
#endif
            if (ret == -ENOMEM) {
                if (bounded_retry &&
                    (k_uptime_get() >= retry_end ||
                     generation != ble_manager_connection_generation() ||
                     !ble_manager_is_connected())) {
                    break;
                }
#ifdef CONFIG_WEARABLE_BLE_COMPLETION_RETRY
                k_sem_take(&tx_completed, K_MSEC(retry_ms));
#else
                k_sleep(K_MSEC(retry_ms));
#endif
            }
        } while (ret == -ENOMEM && ++tries < 400);

        if (ret < 0) {
            LOG_ERR("BLE notify chunk %u/%u failed (%d)", i, total, ret);
            goto out;
        }
    }

    LOG_INF("BLE TX: %u bytes in %u chunks (MTU %u)", len, total, mtu);
    ret = 0;

out:
    if (conn != NULL) {
        bt_conn_unref(conn);
    }
    k_mutex_unlock(&tx_mutex);
    return ret;
}

/* ─── Test message: "TEST" + pattern + CRC32 ─ */
int ble_manager_send_test(uint16_t len)
{
    if (len < 9 || len > BLE_MAX_PACKET_SIZE) {
        return -EINVAL;
    }

    memcpy(test_buf, "TEST", 4);
    for (uint16_t i = 4; i < len - 4; i++) {
        test_buf[i] = (uint8_t)(i & 0xFF);
    }

    uint32_t crc = crc32_ieee(test_buf, len - 4);
    test_buf[len - 4] = crc & 0xFF;
    test_buf[len - 3] = (crc >> 8) & 0xFF;
    test_buf[len - 2] = (crc >> 16) & 0xFF;
    test_buf[len - 1] = (crc >> 24) & 0xFF;

    return ble_manager_send_data(test_buf, len);
}

/* ─── Register RX Callback ───────────────── */
void ble_manager_register_rx_cb(ble_rx_cb_t cb)
{
    rx_callback = cb;
}

/* ─── Notify Status ──────────────────────── */
void ble_manager_notify_status(const char *status)
{
    if (status == NULL) {
        return;
    }
    LOG_INF("Status: %s", status);
    (void)ble_manager_send_data((const uint8_t *)status, strlen(status));
}

void ble_manager_disconnect(void)
{
    struct bt_conn *conn = ref_current_connection();
    if (conn) {
        bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        bt_conn_unref(conn);
    }
}

/* ─── Built-in self test (phone / server.py) ─
 * Every second: 16-byte heartbeat "HB" + counter.
 * Every 5th second: a 4462-byte TEST packet (same size as crypto_packet_t).
 */
#if BLE_SELFTEST
static void selftest_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);

    uint32_t n = 0;

    while (1)
    {
        k_sleep(K_SECONDS(1));

        if (!ble_manager_is_ready()) {
            continue;
        }

        n++;

        if (n % 5 == 0) {
            (void)ble_manager_send_test(4462);
        } else {
            uint8_t hb[16] = { 'H', 'B' };
            hb[2] = n & 0xFF;
            hb[3] = (n >> 8) & 0xFF;
            hb[4] = (n >> 16) & 0xFF;
            hb[5] = (n >> 24) & 0xFF;
            (void)ble_manager_send_data(hb, sizeof(hb));
        }
    }
}

K_THREAD_DEFINE(ble_selftest_tid, 2048,
                selftest_thread, NULL, NULL, NULL,
                8, 0, 0);
#endif