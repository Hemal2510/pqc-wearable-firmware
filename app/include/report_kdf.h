#ifndef WEARABLE_REPORT_KDF_H
#define WEARABLE_REPORT_KDF_H
#include <stdint.h>

int wearable_report_derive_aead(const uint8_t *secret, uint32_t device, uint32_t sequence,
                                uint8_t key[32], uint8_t nonce[12]);

#endif
