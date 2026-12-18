#ifndef CRYPTO_MANAGER_H
#define CRYPTO_MANAGER_H

#include <stdint.h>

uint32_t crypto_manager_device_id(void);
#include <stddef.h>
#include <stdbool.h>

#include <zephyr/toolchain.h>

#include <wolfssl/wolfcrypt/wc_mlkem.h>
#include <wolfssl/wolfcrypt/wc_mldsa.h>

#include "sensor_manager.h"

/* ─── Packet Configuration ───────────────── */
#define MAX_SENSOR_PACKET_SIZE    64

/* ─── Encrypted Packet Structure ───────────
 * Packed: this is the exact wire format the laptop parses.
 * Header (device_id | seq_number | timestamp) = first 12 bytes,
 * used as AEAD associated data and signed.
 */
typedef struct
{
    uint32_t device_id;
    uint32_t seq_number;
    uint32_t timestamp;

    /* ML-KEM ciphertext */
    uint8_t  ciphertext[WC_ML_KEM_768_CIPHER_TEXT_SIZE];
    uint16_t ciphertext_len;

    /* ChaCha20-Poly1305: 16 bytes ciphertext + 16 bytes tag */
    uint8_t  encrypted_data[MAX_SENSOR_PACKET_SIZE];
    uint16_t data_len;

    /* ML-DSA signature */
    uint8_t  signature[WC_MLDSA_65_SIG_SIZE];
    uint16_t signature_len;

    bool     valid;

} __packed crypto_packet_t;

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

/* Trust on first use: the first server key is pinned, different keys are refused.
 * Returns 0 if accepted/identical, -EPERM if refused, -EINVAL on bad size. */
int crypto_manager_set_server_pk(
    const uint8_t *pk,
    size_t len
);

bool crypto_manager_has_server_pk(void);
bool crypto_manager_is_paired(void);

/* Clears the pinned server key (Button 1 held at boot) */
int  crypto_manager_unpair(void);

void crypto_manager_get_mlkem_public_key(
    uint8_t *pk_out,
    size_t *len_out
);

/* *len_out = buffer capacity on entry, key length on return (0 on failure) */
void crypto_manager_get_mldsa_public_key(
    uint8_t *pk_out,
    size_t *len_out
);

void crypto_manager_get_device_public_key(uint8_t *pk_out, size_t *len_out);

/* ─── Encryption / Signing ───────────────── */
int crypto_manager_encrypt_sensor_data(
    const sensor_data_t *data,
    uint32_t request_id,
    crypto_packet_t *packet
);

int crypto_manager_sign_packet(
    crypto_packet_t *packet
);

int crypto_manager_verify_packet(
    const crypto_packet_t *packet
);

#endif /* CRYPTO_MANAGER_H */
