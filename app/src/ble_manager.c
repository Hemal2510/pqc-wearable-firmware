#include "ble_manager.h"

#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/conn.h>

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(ble_manager, LOG_LEVEL_INF);

/* ─── Advertising Data ───────────────────── */
static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS,
                  (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
};

/* ─── Connection Handle ──────────────────── */
static struct bt_conn *current_conn = NULL;

/* ─── TX Buffer ──────────────────────────── */
static uint8_t  tx_buf[BLE_MAX_PACKET_SIZE];
static uint16_t tx_len = 0;

/* ─── RX Callback ────────────────────────── */
static ble_rx_cb_t rx_callback = NULL;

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

static struct bt_uuid_128 pqc_service_uuid =
    BT_UUID_INIT_128(BT_UUID_PQC_SERVICE_VAL);

static struct bt_uuid_128 pqc_tx_uuid =
    BT_UUID_INIT_128(BT_UUID_PQC_TX_VAL);

static struct bt_uuid_128 pqc_rx_uuid =
    BT_UUID_INIT_128(BT_UUID_PQC_RX_VAL);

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
    ARG_UNUSED(offset);
    ARG_UNUSED(flags);

    LOG_INF("BLE RX: %d bytes", len);

    /* Forward to DTLS transport */
    if (rx_callback != NULL)
    {
        rx_callback((const uint8_t *)buf, len);
    }

    return len;
}

/* ─── TX Read Callback ───────────────────── */
static ssize_t on_tx_read(struct bt_conn *conn,
                          const struct bt_gatt_attr *attr,
                          void *buf,
                          uint16_t len,
                          uint16_t offset)
{
    return bt_gatt_attr_read(conn, attr, buf, len,
                             offset, tx_buf, tx_len);
}

/* ─── GATT Service ───────────────────────── */
BT_GATT_SERVICE_DEFINE(
    pqc_service,

    BT_GATT_PRIMARY_SERVICE(&pqc_service_uuid),

    /* TX Characteristic — notify to client */
    BT_GATT_CHARACTERISTIC(
        &pqc_tx_uuid.uuid,
        BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
        BT_GATT_PERM_READ,
        on_tx_read,
        NULL,
        NULL),

    BT_GATT_CCC(NULL,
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

/* ─── Connection Callbacks ───────────────── */
static void on_connected(struct bt_conn *conn, uint8_t err)
{
    if (err)
    {
        LOG_ERR("Connection failed (%d)", err);
        return;
    }

    current_conn = bt_conn_ref(conn);
    LOG_INF("BLE Connected");
}

static void on_disconnected(struct bt_conn *conn,
                            uint8_t reason)
{
    ARG_UNUSED(conn);

    LOG_INF("BLE Disconnected (reason %d)", reason);

    if (current_conn)
    {
        bt_conn_unref(current_conn);
        current_conn = NULL;
    }
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
    .connected    = on_connected,
    .disconnected = on_disconnected,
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

    err = bt_le_adv_start(BT_LE_ADV_CONN,
                          ad, ARRAY_SIZE(ad),
                          NULL, 0);
    if (err)
    {
        LOG_ERR("Advertising failed (%d)", err);
        return err;
    }

    LOG_INF("BLE initialized, advertising started");
    return 0;
}

/* ─── Send Data ──────────────────────────── */
int ble_manager_send_data(const uint8_t *data,
                          uint16_t       len)
{
    if (current_conn == NULL)
    {
        LOG_WRN("BLE not connected, cannot send");
        return -ENOTCONN;
    }

    if (len > BLE_MAX_PACKET_SIZE)
    {
        LOG_ERR("Packet too large: %d", len);
        return -EMSGSIZE;
    }

    memcpy(tx_buf, data, len);
    tx_len = len;

    int ret = bt_gatt_notify(current_conn,
                             &pqc_service.attrs[1],
                             data,
                             len);
    if (ret < 0)
    {
        LOG_ERR("BLE notify failed (%d)", ret);
        return ret;
    }

    LOG_INF("BLE TX: %d bytes", len);
    return 0;
}

/* ─── Register RX Callback ───────────────── */
void ble_manager_register_rx_cb(ble_rx_cb_t cb)
{
    rx_callback = cb;
}

/* ─── Notify Status ──────────────────────── */
void ble_manager_notify_status(const char *status)
{
    if (current_conn == NULL)
    {
        return;
    }

    bt_gatt_notify(current_conn,
                   &pqc_service.attrs[2],
                   status,
                   strlen(status));

    LOG_INF("Status: %s", status);
}

bool ble_manager_is_connected(void)
{
    return (current_conn != NULL);
}

void ble_manager_disconnect(void)
{
    if (current_conn)
    {
        bt_conn_disconnect(current_conn,
                           BT_HCI_ERR_REMOTE_USER_TERM_CONN);
    }
}