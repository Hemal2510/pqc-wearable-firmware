#ifndef CRYPTO_MANAGER_H
#define CRYPTO_MANAGER_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include <wolfssl/wolfcrypt/wc_mlkem.h>
#include <wolfssl/wolfcrypt/wc_mldsa.h>

#include "sensor_manager.h"

/* ─── Packet Configuration ───────────────── */
#define MAX_SENSOR_PACKET_SIZE    64

/* ─── Encrypted Packet Structure ─────────── */
typedef struct
{
    uint32_t device_id;
    uint32_t seq_number;
    uint32_t timestamp;

    /* ML-KEM ciphertext */
    uint8_t  ciphertext[WC_ML_KEM_768_CIPHER_TEXT_SIZE];
    uint16_t ciphertext_len;

    /* ChaCha20-Poly1305 encrypted sensor data */
    uint8_t  encrypted_data[MAX_SENSOR_PACKET_SIZE];
    uint16_t data_len;

    /* ML-DSA signature */
    uint8_t  signature[WC_MLDSA_65_SIG_SIZE];
    uint16_t signature_len;

    bool     valid;

} crypto_packet_t;

/* ─── Status ─────────────────────────────── */
typedef enum
{
    CRYPTO_IDLE,
    CRYPTO_PROCESSING,
    CRYPTO_COMPLETE,
    CRYPTO_ERROR

} crypto_status_t;

/* ─── Initialization ─────────────────────── */
int crypto_manager_init(void);

/* ─── Status ─────────────────────────────── */
crypto_status_t crypto_manager_get_status(void);

/* ─── Key Management ─────────────────────── */
int crypto_manager_generate_keys(void);

int crypto_manager_load_keys(void);

int crypto_manager_set_server_pk(
    const uint8_t *pk,
    size_t len
);

void crypto_manager_get_mlkem_public_key(
    uint8_t *pk_out,
    size_t *len_out
);

void crypto_manager_get_mldsa_public_key(
    uint8_t *pk_out,
    size_t *len_out
);

void crypto_manager_get_device_public_key(uint8_t *pk_out, size_t *len_out);

/* ─── Encryption / Signing ───────────────── */
int crypto_manager_encrypt_sensor_data(
    const sensor_data_t *data,
    crypto_packet_t *packet
);

int crypto_manager_sign_packet(
    crypto_packet_t *packet
);

int crypto_manager_verify_packet(
    const crypto_packet_t *packet
);

#endif /* CRYPTO_MANAGER_H */