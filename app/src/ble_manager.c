#include "ble_manager.h"
#include "measurement_gpio.h"

#include <string.h>
#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include <zephyr/sys/crc.h>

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
static struct bt_conn *current_conn = NULL;
static ble_rx_cb_t     rx_callback  = NULL;

static K_MUTEX_DEFINE(tx_mutex);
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
    int err = bt_le_adv_start(BT_LE_ADV_CONN,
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
    current_conn = bt_conn_ref(conn);
    rx_reset();
    LOG_INF("BLE Connected");
}

static void on_disconnected(struct bt_conn *conn,
                            uint8_t reason)
{
    ARG_UNUSED(conn);

    measurement_gpio_set(MEASUREMENT_CONNECTED, false);
    LOG_INF("BLE Disconnected (reason %d)", reason);

    if (current_conn)
    {
        bt_conn_unref(current_conn);
        current_conn = NULL;
    }
    rx_reset();
}

/* Called once the connection object is fully released: safe to advertise again */
static void on_recycled(void)
{
    int err = start_advertising();
    if (err && err != -EALREADY) {
        LOG_ERR("Advertising restart failed (%d)", err);
    }
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
    .connected    = on_connected,
    .disconnected = on_disconnected,
    .recycled     = on_recycled,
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
    return (current_conn != NULL);
}

bool ble_manager_is_ready(void)
{
    if (current_conn == NULL) {
        return false;
    }
    return bt_gatt_is_subscribed(current_conn,
                                 &pqc_service.attrs[TX_VALUE_ATTR_IDX],
                                 BT_GATT_CCC_NOTIFY);
}

/* ─── Send Data (chunked) ────────────────── */
int ble_manager_send_data(const uint8_t *data,
                          uint16_t       len)
{
    if (current_conn == NULL)
    {
        LOG_WRN("BLE not connected, cannot send");
        return -ENOTCONN;
    }

    if (len == 0 || len > BLE_MAX_PACKET_SIZE)
    {
        LOG_ERR("Bad message size: %d", len);
        return -EMSGSIZE;
    }

    if (!ble_manager_is_ready())
    {
        LOG_WRN("Client has not enabled notifications yet");
        return -EACCES;
    }

    k_mutex_lock(&tx_mutex, K_FOREVER);

    int ret = 0;
    uint16_t mtu = bt_gatt_get_mtu(current_conn);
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

    for (uint16_t i = 0; i < total; i++)
    {
        uint16_t off = i * payload;
        uint16_t n = MIN(payload, (uint16_t)(len - off));

        chunk_buf[0] = tx_msg_id;
        chunk_buf[1] = (uint8_t)i;
        chunk_buf[2] = (uint8_t)total;
        memcpy(&chunk_buf[CHUNK_HDR], &data[off], n);

        int tries = 0;
        do {
            ret = bt_gatt_notify(current_conn,
                                 &pqc_service.attrs[TX_VALUE_ATTR_IDX],
                                 chunk_buf,
                                 n + CHUNK_HDR);
            if (ret == -ENOMEM) {
                k_sleep(K_MSEC(5));   /* TX buffers full, wait for the radio */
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
    if (current_conn)
    {
        bt_conn_disconnect(current_conn,
                           BT_HCI_ERR_REMOTE_USER_TERM_CONN);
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