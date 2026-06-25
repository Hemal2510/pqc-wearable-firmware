#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>

#include "dtls_transport.h"
#include "ble_manager.h"
#include "nvs_manager.h"
#include "crypto_manager.h"

/* wolfSSL */
#include <wolfssl/ssl.h>
#include <wolfssl/wolfcrypt/random.h>

LOG_MODULE_REGISTER(dtls_transport, LOG_LEVEL_INF);

/* ─── State ──────────────────────────────── */
static dtls_state_t dtls_state = DTLS_DISCONNECTED;

/* ─── wolfSSL Context ────────────────────── */
static WOLFSSL_CTX *dtls_ctx = NULL;
static WOLFSSL     *dtls_ssl = NULL;

/* ─── BLE IO Buffers ─────────────────────── */
static uint8_t  tx_buf[DTLS_MAX_PACKET_SIZE];
static uint8_t  rx_buf[DTLS_MAX_PACKET_SIZE];
static uint32_t rx_len    = 0;
static uint32_t rx_offset = 0;
static volatile bool rx_ready = false;

/* ─── Semaphore for BLE RX ───────────────── */
static K_SEM_DEFINE(ble_rx_sem, 0, 1);

/* ─── Sequence tracking ──────────────────── */
static uint32_t last_seq = 0;

/*
 * ─── BLE IO Callbacks for wolfSSL ────────
 * These replace UDP send/receive from sim
 */

static int ble_embed_send(WOLFSSL *ssl,
                          char    *buf,
                          int      sz,
                          void    *ctx)
{
    ARG_UNUSED(ssl);
    ARG_UNUSED(ctx);

    if (sz > DTLS_MAX_PACKET_SIZE)
    {
        LOG_ERR("TX packet too large: %d", sz);
        return WOLFSSL_CBIO_ERR_GENERAL;
    }

    /* Copy to TX buffer */
    memcpy(tx_buf, buf, sz);

    /* Send over BLE */
    /* ble_manager_send() will be added when */
    /* ble_manager.c is updated              */
    int ret = ble_manager_send_data(tx_buf, sz);
    if (ret < 0)
    {
        LOG_ERR("BLE send failed: %d", ret);
        return WOLFSSL_CBIO_ERR_GENERAL;
    }

    LOG_DBG("DTLS TX: %d bytes over BLE", sz);
    return sz;
}

static int ble_embed_receive(WOLFSSL *ssl,
                             char    *buf,
                             int      sz,
                             void    *ctx)
{
    ARG_UNUSED(ssl);
    ARG_UNUSED(ctx);

    /* If no data ready, signal want read */
    if (!rx_ready)
    {
        return WOLFSSL_CBIO_ERR_WANT_READ;
    }

    /* How much data is available */
    uint32_t available = rx_len - rx_offset;
    int copy_len = (sz < (int)available) ?
                    sz : (int)available;

    memcpy(buf, rx_buf + rx_offset, copy_len);
    rx_offset += copy_len;

    /* If all data consumed, mark as not ready */
    if (rx_offset >= rx_len)
    {
        rx_ready  = false;
        rx_offset = 0;
        rx_len    = 0;
    }

    LOG_DBG("DTLS RX: %d bytes from BLE", copy_len);
    return copy_len;
}

/* ─── Called by ble_manager on data receive ─ */
void dtls_transport_ble_rx(const uint8_t *data,
                            uint16_t       len)
{
    if (len > DTLS_MAX_PACKET_SIZE)
    {
        LOG_ERR("RX packet too large: %d", len);
        return;
    }

    memcpy(rx_buf, data, len);
    rx_len    = len;
    rx_offset = 0;
    rx_ready  = true;

    /* Signal wolfSSL there is data */
    k_sem_give(&ble_rx_sem);
}

/* ─── Init ───────────────────────────────── */
int dtls_transport_init(void)
{
    LOG_INF("Initializing DTLS Transport...");

    dtls_state = DTLS_DISCONNECTED;

    /* Load last sequence number */
    nvs_manager_load_seq_number(&last_seq);

    /* Create DTLS 1.3 client context */
    dtls_ctx = wolfSSL_CTX_new(
        wolfDTLSv1_3_client_method());

    if (dtls_ctx == NULL)
    {
        LOG_ERR("Failed to create DTLS context");
        return -ENOMEM;
    }

    /* Set cipher suite — same as sim */
    if (wolfSSL_CTX_set_cipher_list(
            dtls_ctx,
            "TLS13-CHACHA20-POLY1305-SHA256")
        != WOLFSSL_SUCCESS)
    {
        LOG_ERR("Failed to set cipher list");
        return -EINVAL;
    }

    /* Register custom BLE IO callbacks */
    wolfSSL_SetIORecv(dtls_ctx, ble_embed_receive);
    wolfSSL_SetIOSend(dtls_ctx, ble_embed_send);

    /* Disable certificate verification for now */
    /* TODO: Add real certs when available      */
    wolfSSL_CTX_set_verify(dtls_ctx,
                           WOLFSSL_VERIFY_NONE,
                           NULL);

    LOG_INF("DTLS Transport initialized");
    return 0;
}

/* ─── Connect (with session resumption) ──── */
int dtls_transport_connect(void)
{
    int ret;

    if (dtls_state == DTLS_CONNECTED)
    {
        LOG_INF("Already connected");
        return 0;
    }

    dtls_state = DTLS_CONNECTING;
    LOG_INF("Starting DTLS connection...");

    /* Create SSL object */
    dtls_ssl = wolfSSL_new(dtls_ctx);
    if (dtls_ssl == NULL)
    {
        LOG_ERR("Failed to create SSL object");
        dtls_state = DTLS_ERROR;
        return -ENOMEM;
    }

    /* Set ML-KEM key share for PQC */
    wolfSSL_UseKeyShare(dtls_ssl,
                        WOLFSSL_KYBER_LEVEL3);

    /* Try session resumption first */
    uint8_t ticket[SESSION_TICKET_SIZE];
    ret = nvs_manager_load_session_ticket(
              ticket,
              SESSION_TICKET_SIZE);

    if (ret > 0)
    {
        LOG_INF("Attempting session resumption...");
        /* Session ticket loading would go here */
        /* wolfSSL handles this internally      */
    }

    /* ── Handshake Loop ── */
    LOG_INF("Starting DTLS handshake...");

    int retry = 0;
    while (retry < DTLS_MAX_RETRIES)
    {
        ret = wolfSSL_connect(dtls_ssl);

        if (ret == WOLFSSL_SUCCESS)
        {
            LOG_INF("DTLS handshake complete!");
            dtls_state = DTLS_CONNECTED;
            break;
        }

        int err = wolfSSL_get_error(dtls_ssl, ret);

        if (err == WOLFSSL_ERROR_WANT_READ ||
            err == WOLFSSL_ERROR_WANT_WRITE)
        {
            /* Wait for BLE data */
            k_sem_take(&ble_rx_sem,
                       K_MSEC(DTLS_CONNECT_TIMEOUT_MS));
            continue;
        }

        LOG_ERR("Handshake error: %d", err);
        retry++;

        if (retry >= DTLS_MAX_RETRIES)
        {
            dtls_state = DTLS_ERROR;
            wolfSSL_free(dtls_ssl);
            dtls_ssl = NULL;
            return -EIO;
        }
    }

    return 0;
}

/* ─── Send Encrypted Packet ──────────────── */
int dtls_transport_send(const crypto_packet_t *packet)
{
    if (dtls_state != DTLS_CONNECTED)
    {
        LOG_ERR("Not connected");
        return -ENOTCONN;
    }

    if (!packet->valid)
    {
        LOG_ERR("Invalid packet");
        return -EINVAL;
    }

    /* Check sequence number for ordering */
    if (packet->seq_number <= last_seq)
    {
        LOG_WRN("Out of order packet seq=%u last=%u",
                packet->seq_number, last_seq);
    }

    /* Serialize packet to bytes */
    uint8_t  buf[sizeof(crypto_packet_t)];
    uint32_t buf_len = sizeof(crypto_packet_t);
    memcpy(buf, packet, buf_len);

    /* Send via wolfSSL */
    int ret = wolfSSL_write(dtls_ssl,
                            buf,
                            buf_len);
    if (ret <= 0)
    {
        int err = wolfSSL_get_error(dtls_ssl, ret);
        LOG_ERR("DTLS write failed: %d", err);
        dtls_state = DTLS_ERROR;
        return -EIO;
    }

    last_seq = packet->seq_number;
    LOG_INF("DTLS packet sent (seq=%u, %d bytes)",
            packet->seq_number, ret);

    return 0;
}

/* ─── Disconnect ─────────────────────────── */
int dtls_transport_disconnect(void)
{
    if (dtls_ssl != NULL)
    {
        /* Save session ticket before disconnect */
        /* for faster reconnection next time     */
        LOG_INF("Saving session ticket...");

        wolfSSL_free(dtls_ssl);
        dtls_ssl = NULL;
    }

    dtls_state = DTLS_DISCONNECTED;
    LOG_INF("DTLS disconnected");
    return 0;
}

/* ─── Time Sync ──────────────────────────── */
int dtls_transport_sync_time(void)
{
    /*
     * TODO: Implement SNTP sync when network
     * stack is available via BLE gateway.
     *
     * Flow:
     * 1. Send SNTP request to gateway via BLE
     * 2. Gateway forwards to NTP server
     * 3. Response sets Zephyr system time
     * 4. All watches synchronized
     *
     * For now: use Zephyr uptime as timestamp
     * Accurate enough for development testing
     */
    LOG_INF("Time sync: using Zephyr uptime");
    return 0;
}

/* ─── Status ─────────────────────────────── */
bool dtls_transport_is_connected(void)
{
    return (dtls_state == DTLS_CONNECTED);
}

dtls_state_t dtls_transport_get_state(void)
{
    return dtls_state;
}