#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/hmac.h>
#include "report_kdf.h"

int wearable_report_derive_aead(const uint8_t *secret, uint32_t device, uint32_t sequence,
                                uint8_t key[32], uint8_t nonce[12])
{
    static const uint8_t salt[] = {'P', 'Q', 'C', 'W', '-', 'v', '1'};
    uint8_t info[17], okm[44];

    memcpy(info, "pqcw-aead", 9);
    sys_put_le32(device, info + 9);
    sys_put_le32(sequence, info + 13);

    int ret = wc_HKDF(WC_SHA256, secret, 32, salt, sizeof(salt),
                      info, sizeof(info), okm, sizeof(okm));
    if (ret == 0) {
        memcpy(key, okm, 32);
        memcpy(nonce, okm + 32, 12);
    }

    volatile uint8_t *out = okm;
    for (size_t i = 0; i < sizeof(okm); i++) {
        out[i] = 0;
    }
    return ret;
}
