#ifndef MLKEM_PUBLIC_CACHE_H
#define MLKEM_PUBLIC_CACHE_H

#include <stdint.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/wc_mlkem.h>

enum mlkem_profile_stage {
    MLKEM_PROFILE_MATRIX,
    MLKEM_PROFILE_NOISE,
    MLKEM_PROFILE_POLY,
    MLKEM_PROFILE_ENCODING,
    MLKEM_PROFILE_STAGES,
};

typedef uint32_t MlkemProfileTick;

int wearable_mlkem_prepare_public(MlKemKey *key);
int wearable_mlkem_import_public(MlKemKey *key, const uint8_t *encoded, int prepare);
MlkemProfileTick wearable_mlkem_profile_start(void);
void wearable_mlkem_profile_stop(enum mlkem_profile_stage stage, MlkemProfileTick begin);
void wearable_mlkem_profile_enable(void);
void wearable_mlkem_profile_read(uint64_t elapsed[MLKEM_PROFILE_STAGES]);

#endif
