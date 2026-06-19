#ifndef NVS_MANAGER_H
#define NVS_MANAGER_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* ─── NVS Key IDs ────────────────────────── */
#define NVS_ID_DEVICE_ID        1
#define NVS_ID_KYBER_PK         2
#define NVS_ID_KYBER_SK         3
#define NVS_ID_SESSION_TICKET   4
#define NVS_ID_SEQ_NUMBER       5
#define NVS_ID_SERVER_PK        6

/* ─── Kyber Key Sizes (Kyber-768) ────────── */
#define KYBER_PUBLIC_KEY_SIZE   1184
#define KYBER_SECRET_KEY_SIZE   2400
#define SESSION_TICKET_SIZE     256
#define SERVER_PK_SIZE          1184

/* ─── Init ───────────────────────────────── */
int nvs_manager_init(void);

/* ─── Device ID ──────────────────────────── */
int nvs_manager_save_device_id(uint32_t id);
int nvs_manager_load_device_id(uint32_t *id);

/* ─── Kyber Keys ─────────────────────────── */
int nvs_manager_save_kyber_pk(const uint8_t *pk,
                               size_t len);
int nvs_manager_load_kyber_pk(uint8_t *pk,
                               size_t len);

int nvs_manager_save_kyber_sk(const uint8_t *sk,
                               size_t len);
int nvs_manager_load_kyber_sk(uint8_t *sk,
                               size_t len);

/* ─── Session Ticket ─────────────────────── */
int nvs_manager_save_session_ticket(const uint8_t *ticket,
                                     size_t len);
int nvs_manager_load_session_ticket(uint8_t *ticket,
                                     size_t len);
bool nvs_manager_has_session_ticket(void);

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