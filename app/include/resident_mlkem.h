#ifndef WEARABLE_RESIDENT_MLKEM_H
#define WEARABLE_RESIDENT_MLKEM_H

#include <wolfssl/wolfcrypt/wc_mlkem.h>

int wearable_mlkem_prepare_public_matrix(MlKemKey *key);

#endif
