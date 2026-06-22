#ifndef CRYPTO_MANAGER_H
#define CRYPTO_MANAGER_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "sensor_manager.h"

/* ─── Key Sizes ──────────────────────────── */
#define KYBER768_PUBLIC_KEY_SIZE    1184
#define KYBER768_PRIVATE_KEY_SIZE   2400
#define KYBER768_CIPHERTEXT_SIZE    1088
#define KYBER768_SS_SIZE              32

#define MLDSA65_PUBLIC_KEY_SIZE     1952
#define MLDSA65_PRIVATE_KEY_SIZE    4032
#define MLDSA65_SIG_SIZE            3293

/* ─── Encrypted Packet Structure ─────────── */
typedef struct {
    uint32_t device_id;
    uint32_t seq_number;
    uint32_t timestamp;
    uint8_t  ciphertext[KYBER768_CIPHERTEXT_SIZE];
    uint8_t  encrypted_data[64];
    uint8_t  signature[MLDSA65_SIG_SIZE];
    uint16_t data_len;
    bool     valid;
} crypto_packet_t;

/* ─── Status ─────────────────────────────── */
typedef enum {
    CRYPTO_IDLE,
    CRYPTO_PROCESSING,
    CRYPTO_COMPLETE,
    CRYPTO_ERROR
} crypto_status_t;

/* ─── Functions ──────────────────────────── */
int              crypto_manager_init(void);
crypto_status_t  crypto_manager_get_status(void);
int              crypto_manager_encrypt_sensor_data(
                     const sensor_data_t *data,
                     crypto_packet_t     *packet);
int              crypto_manager_sign_packet(
                     crypto_packet_t *packet);
int              crypto_manager_set_server_pk(
                     const uint8_t *pk,
                     size_t         len);
void             crypto_manager_get_device_public_key(
                     uint8_t *pk_out,
                     size_t  *len_out);

#endif