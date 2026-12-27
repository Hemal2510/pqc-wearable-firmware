#ifndef BLE_MANAGER_H
#define BLE_MANAGER_H

#include <stdint.h>
#include <stdbool.h>

/* ─── Config ─────────────────────────────── */
/* Max size of one *message* (before chunking). Must hold crypto_packet_t (~4.5 KB) */
#define BLE_MAX_PACKET_SIZE    5120


/* ─── RX Callback Type ───────────────────── */
/* Called with a fully reassembled message, from the BT RX context.
 * Keep it short: copy the data and hand off to a thread/queue. */
typedef void (*ble_rx_cb_t)(const uint8_t *data,
                            uint16_t len);

/* ─── Functions ──────────────────────────── */
int  ble_manager_init(void);

/* Sends one message. It is chunked automatically to fit the ATT MTU.
 * Returns 0 on success, negative errno on failure. */
int  ble_manager_send_data(const uint8_t *data,
                           uint16_t len);

/* Sends a test message: "TEST" + pattern + CRC32 (little endian) */
int  ble_manager_send_test(uint16_t len);

void ble_manager_register_rx_cb(ble_rx_cb_t cb);
void ble_manager_register_state_cb(void (*cb)(void));
uint32_t ble_manager_connection_generation(void);

void ble_manager_notify_status(const char *status);

bool ble_manager_is_connected(void);

/* Connected AND client has enabled notifications */
bool ble_manager_is_ready(void);

int ble_manager_send_for_generation(const uint8_t *data, uint16_t len,
                                    uint32_t expected_generation);
uint16_t ble_manager_att_mtu(void);
void ble_manager_disconnect(void);

#endif