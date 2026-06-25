#include "ble_manager.h"

#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/gatt.h>

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(ble_manager, LOG_LEVEL_INF);

/* Advertising Data */
static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS,
                  (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
};

/* Characteristic Value */
static char pqc_status[50] = "PQC Ready";

/* Custom UUIDs */
#define BT_UUID_PQC_SERVICE_VAL \
    BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef0)

#define BT_UUID_PQC_STATUS_VAL \
    BT_UUID_128_ENCODE(0x12345679, 0x1234, 0x5678, 0x1234, 0x56789abcdef0)

static struct bt_uuid_128 pqc_service_uuid =
    BT_UUID_INIT_128(BT_UUID_PQC_SERVICE_VAL);

static struct bt_uuid_128 pqc_status_uuid =
    BT_UUID_INIT_128(BT_UUID_PQC_STATUS_VAL);

/* Read Callback */
static ssize_t read_pqc_status(struct bt_conn *conn,
                               const struct bt_gatt_attr *attr,
                               void *buf,
                               uint16_t len,
                               uint16_t offset)
{
    const char *value = attr->user_data;

    return bt_gatt_attr_read(conn,
                             attr,
                             buf,
                             len,
                             offset,
                             value,
                             strlen(value));
}

/* PQC Service */
BT_GATT_SERVICE_DEFINE(
    pqc_service,

    BT_GATT_PRIMARY_SERVICE(&pqc_service_uuid),

    BT_GATT_CHARACTERISTIC(
        &pqc_status_uuid.uuid,
        BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
        BT_GATT_PERM_READ,
        read_pqc_status,
        NULL,
        pqc_status),

    BT_GATT_CCC(
        NULL,
        BT_GATT_PERM_READ | BT_GATT_PERM_WRITE)
);

int ble_manager_init(void)
{
    int err;

    LOG_INF("Initializing BLE...");

    err = bt_enable(NULL);

    if (err)
    {
        LOG_ERR("BLE initialization failed (%d)", err);
        return err;
    }

    LOG_INF("BLE initialized successfully");

    err = bt_le_adv_start(BT_LE_ADV_CONN,
                          ad,
                          ARRAY_SIZE(ad),
                          NULL,
                          0);

    if (err)
    {
        LOG_ERR("Advertising failed (%d)", err);
        return err;
    }

    LOG_INF("Advertising started");

    return 0;
}
void ble_manager_notify_status(const char *status)
{
    strncpy(pqc_status,
            status,
            sizeof(pqc_status) - 1);

    pqc_status[sizeof(pqc_status) - 1] = '\0';

    bt_gatt_notify(
        NULL,
        &pqc_service.attrs[2],
        pqc_status,
        strlen(pqc_status));

    LOG_INF("Notification sent: %s", pqc_status);
}

int ble_manager_send_data(const uint8_t *data,
                          uint16_t       len)
{
    ARG_UNUSED(data);
    ARG_UNUSED(len);

    /* TODO: implement real BLE data send */
    LOG_INF("BLE send: %d bytes", len);
    return 0;
}