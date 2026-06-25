#ifndef DTLS_TRANSPORT_H
#define DTLS_TRANSPORT_H

#include <stdint.h>
#include <stdbool.h>

#include "crypto_manager.h"

/* ─── Config ─────────────────────────────── */
#define DTLS_MAX_PACKET_SIZE    2048
#define DTLS_CONNECT_TIMEOUT_MS 5000
#define DTLS_MAX_RETRIES        3

/* ─── Status ─────────────────────────────── */
typedef enum {
    DTLS_DISCONNECTED,
    DTLS_CONNECTING,
    DTLS_CONNECTED,
    DTLS_ERROR
} dtls_state_t;

/* ─── Functions ──────────────────────────── */
int          dtls_transport_init(void);
int          dtls_transport_connect(void);
int          dtls_transport_send(const crypto_packet_t *packet);
int          dtls_transport_disconnect(void);
bool         dtls_transport_is_connected(void);
dtls_state_t dtls_transport_get_state(void);
int          dtls_transport_sync_time(void);

/* ─── BLE RX Callback ────────────────────── */
/* Called by ble_manager when data arrives    */
void dtls_transport_ble_rx(const uint8_t *data,
                           uint16_t       len);

#endif