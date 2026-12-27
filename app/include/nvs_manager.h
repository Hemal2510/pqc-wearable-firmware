#ifndef NVS_MANAGER_H
#define NVS_MANAGER_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include <wolfssl/wolfcrypt/wc_mlkem.h>

/* ─── NVS Key IDs ────────────────────────── */
#define NVS_ID_DEVICE_ID        1
#define NVS_ID_KYBER_PK         2
#define NVS_ID_KYBER_SK         3
#define NVS_ID_SEQ_NUMBER       4
#define NVS_ID_SERVER_PK        5
#define NVS_ID_MLDSA_SEED       6
#define MLDSA_SEED_SIZE         32

/* ─── Kyber Key Sizes (Kyber-768) ────────── */
#define KYBER_PUBLIC_KEY_SIZE   WC_ML_KEM_768_PUBLIC_KEY_SIZE
#define KYBER_SECRET_KEY_SIZE   WC_ML_KEM_768_PRIVATE_KEY_SIZE
#define SERVER_PK_SIZE          WC_ML_KEM_768_PUBLIC_KEY_SIZE

/* ─── Init ───────────────────────────────── */
int nvs_manager_init(void);

/* ─── Device ID ──────────────────────────── */
int nvs_manager_save_device_id(uint32_t id);
int nvs_manager_load_device_id(uint32_t *id);
int nvs_manager_load_mldsa_seed(uint8_t seed[MLDSA_SEED_SIZE]);
int nvs_manager_save_mldsa_seed(const uint8_t seed[MLDSA_SEED_SIZE]);

/* ─── Kyber Keys ─────────────────────────── */
int nvs_manager_save_kyber_pk(const uint8_t *pk,
                               size_t len);
int nvs_manager_load_kyber_pk(uint8_t *pk,
                               size_t len);

int nvs_manager_save_kyber_sk(const uint8_t *sk,
                               size_t len);
int nvs_manager_load_kyber_sk(uint8_t *sk,
                               size_t len);


/* ─── Sequence Number ────────────────────── */
int nvs_manager_save_seq_number(uint32_t seq);
int nvs_manager_load_seq_number(uint32_t *seq);
int nvs_manager_increment_seq(uint32_t *new_seq);

/* ─── Server Public Key ──────────────────── */
int nvs_manager_save_server_pk(const uint8_t *pk,
                                size_t len);
int nvs_manager_load_server_pk(uint8_t *pk,
                                size_t len);

/* ─── Utility ────────────────────────────── */
int nvs_manager_clear_all(void);

#endif
