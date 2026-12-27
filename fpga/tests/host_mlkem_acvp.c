/* Isolated test driver. Inputs are binary records from host_mlkem_acvp.py. */
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <io.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/wc_mlkem.h>
#ifdef WEARABLE_MLKEM_PUBLIC_CACHE
#include "mlkem_public_cache.h"

MlkemProfileTick wearable_mlkem_profile_start(void)
{
    return 0;
}

void wearable_mlkem_profile_stop(enum mlkem_profile_stage stage, MlkemProfileTick begin)
{
    (void)stage;
    (void)begin;
}
#endif

#ifdef CONFIG_WEARABLE_FPGA_PACKED_PROTOCOL
#include "fpga_bridge.h"
static unsigned int offload_failures;

int fpga_mlkem_matrix_enabled(void)
{
    return 1;
}

#ifdef CONFIG_WEARABLE_FPGA_FULL_ENCAP
int fpga_full_encapsulate(const int16_t *matrix, const int16_t *public_vector,
                         const uint8_t digest[32], const uint8_t random[32],
                         uint8_t ciphertext[1088], uint8_t secret[32])
{
    (void)matrix; (void)public_vector; (void)digest; (void)random;
    (void)ciphertext; (void)secret;
    offload_failures++;
    return -1;
}
#else
int fpga_matrix_inverse(const int16_t *matrix, const int16_t *public_vector,
                        const int16_t *noise, const uint8_t digest[32],
                        const int16_t *e1, const int16_t *e2, const int16_t *message,
                        int16_t *u, int16_t *v)
{
    (void)matrix; (void)public_vector; (void)noise; (void)digest;
    (void)e1; (void)e2; (void)message; (void)u; (void)v;
    offload_failures++;
    return -1;
}
#endif
#endif

#define PK WC_ML_KEM_768_PUBLIC_KEY_SIZE
#define SK WC_ML_KEM_768_PRIVATE_KEY_SIZE
#define CT WC_ML_KEM_768_CIPHER_TEXT_SIZE

static MlKemKey key;
static byte a[4096], b[4096], c[4096], d[4096], seed[64], out[SK], secret[32];

static int read_field(byte target[4096], word32 *length)
{
    byte size[2];
    if (fread(size, 1, sizeof(size), stdin) != sizeof(size)) {
        return -1;
    }
    *length = size[0] | ((word32)size[1] << 8);
    return *length > 4096 || fread(target, 1, *length, stdin) != *length ? -1 : 0;
}

static int make_key(word32 lengths[4])
{
    if (lengths[0] != 32 || lengths[1] != 32 || lengths[2] != PK || lengths[3] != SK) {
        return -1;
    }
    memcpy(seed, a, 32);
    memcpy(seed + 32, b, 32);
    return wc_MlKemKey_MakeKeyWithRandom(&key, seed, sizeof(seed)) ||
           wc_MlKemKey_EncodePublicKey(&key, out, PK) || memcmp(out, c, PK) ||
           wc_MlKemKey_EncodePrivateKey(&key, out, SK) || memcmp(out, d, SK);
}

static int encapsulate(word32 lengths[4])
{
    if (lengths[0] != PK || lengths[1] != 32 || lengths[2] != CT || lengths[3] != 32) {
        return -1;
    }
    if (wc_MlKemKey_DecodePublicKey(&key, a, PK)) {
        return -1;
    }
#ifdef WEARABLE_MLKEM_PUBLIC_CACHE
    if (wearable_mlkem_prepare_public(&key)) {
        return -1;
    }
#endif
    return wc_MlKemKey_EncapsulateWithRandom(&key, out, secret, b, 32) ||
           memcmp(out, c, CT) || memcmp(secret, d, 32);
}

int main(void)
{
    if (_setmode(_fileno(stdin), _O_BINARY) < 0) {
        return 1;
    }
    byte header[4];
    size_t count;
    while ((count = fread(header, 1, sizeof(header), stdin)) != 0) {
        word32 lengths[4];
        if (count != sizeof(header) || read_field(a, &lengths[0]) ||
            wc_MlKemKey_Init(&key, WC_ML_KEM_768, NULL, INVALID_DEVID)) {
            return 1;
        }
        int failed = 1;
        switch (header[0]) {
        case 1:
        case 2:
            if (!read_field(b, &lengths[1]) && !read_field(c, &lengths[2]) &&
                !read_field(d, &lengths[3])) {
                failed = header[0] == 1 ? make_key(lengths) : encapsulate(lengths);
            }
            break;
        case 3:
            if (!read_field(b, &lengths[1]) && !read_field(c, &lengths[2])) {
                failed = lengths[2] != 32 ||
                         wc_MlKemKey_DecodePrivateKey(&key, a, lengths[0]) ||
                         wc_MlKemKey_Decapsulate(&key, secret, b, lengths[1]) ||
                         memcmp(secret, c, 32);
            }
            break;
        case 4:
            failed = (wc_MlKemKey_DecodePublicKey(&key, a, lengths[0]) == 0) != header[1];
            break;
        case 5:
            failed = (wc_MlKemKey_DecodePrivateKey(&key, a, lengths[0]) == 0) != header[1];
            break;
        }
        wc_MlKemKey_Free(&key);
        if (failed) {
            fprintf(stderr, "ACVP case %u operation %u failed\n",
                    header[2] | ((unsigned int)header[3] << 8), header[0]);
            return 1;
        }
    }
#ifdef CONFIG_WEARABLE_FPGA_PACKED_PROTOCOL
    if (!offload_failures) {
        fprintf(stderr, "No FPGA fallback was exercised\n");
        return 1;
    }
    printf("PASS: %u injected FPGA failures fell back to exact ACVP outputs\n", offload_failures);
#endif
    return ferror(stdin) != 0;
}
