#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/wc_mlkem.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include "resident_mlkem.h"

/* This adapter is specific to the pinned wolfCrypt layout. The existing
 * encapsulator consumes the same untransposed public matrix as key generation. */
#if !defined(WOLFSSL_MLKEM_CACHE_A) || defined(WOLFSSL_MLKEM_DYNAMIC_KEYS) || \
    defined(WOLFSSL_MLKEM_ENCAPSULATE_SMALL_MEM)
#error "Resident import requires the fixed-layout wolfCrypt matrix cache"
#endif

int wearable_mlkem_prepare_public_matrix(MlKemKey *key)
{
    if (key->type != WC_ML_KEM_768 || (key->flags & MLKEM_FLAG_PUB_SET) == 0 ||
        (key->flags & MLKEM_FLAG_PRIV_SET) != 0) {
        return BAD_FUNC_ARG;
    }

    key->flags &= ~MLKEM_FLAG_A_SET;
    mlkem_prf_init(&key->prf);
    int ret = mlkem_gen_matrix(&key->prf, key->a, WC_ML_KEM_768_K, key->pubSeed, 0);
    if (ret == 0) {
        key->flags |= MLKEM_FLAG_A_SET;
    }
    return ret;
}
