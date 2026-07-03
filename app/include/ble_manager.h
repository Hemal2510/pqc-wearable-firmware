#ifndef BLE_MANAGER_H
#define BLE_MANAGER_H

#include <stdint.h>
#include <stdbool.h>

/* ─── Config ─────────────────────────────── */
#define BLE_MAX_PACKET_SIZE    512

/* ─── RX Callback Type ───────────────────── */
typedef void (*ble_rx_cb_t)(const uint8_t *data,
                            uint16_t len);

/* ─── Functions ──────────────────────────── */
int  ble_manager_init(void);

int  ble_manager_send_data(const uint8_t *data,
                           uint16_t len);

void ble_manager_register_rx_cb(ble_rx_cb_t cb);

void ble_manager_notify_status(const char *status);

bool ble_manager_is_connected(void);

void ble_manager_disconnect(void);

#endif