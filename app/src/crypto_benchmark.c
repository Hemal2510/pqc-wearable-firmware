#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/random/random.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/wolfcrypt/wc_mlkem.h>
#include <wolfssl/wolfcrypt/wc_mldsa.h>
#include <wolfssl/wolfcrypt/chacha20_poly1305.h>
#include <wolfssl/wolfcrypt/hmac.h>

#include "measurement_gpio.h"

enum operation {
    BENCH_EMPTY, BENCH_KEM_KEYGEN, BENCH_KEM_IMPORT, BENCH_ENCAP, BENCH_DECAP, BENCH_DSA_INIT, BENCH_DSA_KEYGEN,
    BENCH_SIGN, BENCH_VERIFY, BENCH_HKDF, BENCH_ENCRYPT, BENCH_DECRYPT, BENCH_RNG_INIT, BENCH_RNG_GENERATE, BENCH_ENTROPY, BENCH_RESEED
};

static WC_RNG rng;
static WC_RNG temporary_rng;
static MlKemKey receiver, sender, temporary_kem;
static wc_MlDsaKey signer, verifier, temporary_dsa;
static byte kem_pk[WC_ML_KEM_768_PUBLIC_KEY_SIZE];
static byte dsa_pk[WC_MLDSA_65_PUB_KEY_SIZE];
static byte ciphertext[WC_ML_KEM_768_CIPHER_TEXT_SIZE];
static byte secret[32], recovered[32], key[32], nonce[12], tag[16];
static byte signature[WC_MLDSA_65_SIG_SIZE];
static const byte message[16] = "wearable bench";
static byte reseed_material[48];
static byte encrypted[sizeof(message)], decrypted[sizeof(message)];
static word32 signature_len;
static int verified;

static int sign_message(void)
{
    signature_len = sizeof(signature);
    return wc_MlDsaKey_SignCtx(&signer, NULL, 0, signature, &signature_len,
                              message, sizeof(message), &rng);
}

static int verify_message(void)
{
    return wc_MlDsaKey_VerifyCtx(&verifier, signature, signature_len, NULL, 0,
                                message, sizeof(message), &verified);
}

static int setup(void)
{
    int ret = wc_InitRng(&rng);
    word32 public_len = sizeof(dsa_pk);
    if (!ret) ret = wc_MlKemKey_Init(&receiver, WC_ML_KEM_768, NULL, INVALID_DEVID);
    if (!ret) ret = wc_MlKemKey_MakeKey(&receiver, &rng);
    if (!ret) ret = wc_MlKemKey_EncodePublicKey(&receiver, kem_pk, sizeof(kem_pk));
    if (!ret) ret = wc_MlKemKey_Init(&sender, WC_ML_KEM_768, NULL, INVALID_DEVID);
    if (!ret) ret = wc_MlKemKey_DecodePublicKey(&sender, kem_pk, sizeof(kem_pk));
    if (!ret) ret = wc_MlDsaKey_Init(&signer, NULL, INVALID_DEVID);
    if (!ret) ret = wc_MlDsaKey_SetParams(&signer, WC_ML_DSA_65);
    if (!ret) ret = wc_MlDsaKey_MakeKey(&signer, &rng);
    if (!ret) ret = wc_MlDsaKey_ExportPubRaw(&signer, dsa_pk, &public_len);
    if (!ret) ret = wc_MlDsaKey_Init(&verifier, NULL, INVALID_DEVID);
    if (!ret) ret = wc_MlDsaKey_SetParams(&verifier, WC_ML_DSA_65);
    if (!ret) ret = wc_MlDsaKey_ImportPubRaw(&verifier, dsa_pk, public_len);
    if (!ret) ret = wc_RNG_GenerateBlock(&rng, key, sizeof(key));
    return ret;
}

static int encrypt_message(void)
{
    return wc_ChaCha20Poly1305_Encrypt(key, nonce, NULL, 0, message,
                                      sizeof(message), encrypted, tag);
}

static int decrypt_message(void)
{
    return wc_ChaCha20Poly1305_Decrypt(key, nonce, NULL, 0, encrypted,
                                      sizeof(encrypted), tag, decrypted);
}

static int prepare(enum operation operation)
{
    switch (operation) {
    case BENCH_KEM_KEYGEN:
    case BENCH_KEM_IMPORT:
        return wc_MlKemKey_Init(&temporary_kem, WC_ML_KEM_768, NULL, INVALID_DEVID);
    case BENCH_DSA_KEYGEN: {
        int ret = wc_MlDsaKey_Init(&temporary_dsa, NULL, INVALID_DEVID);
        if (!ret) {
            ret = wc_MlDsaKey_SetParams(&temporary_dsa, WC_ML_DSA_65);
            if (ret) wc_MlDsaKey_Free(&temporary_dsa);
        }
        return ret;
    }
    case BENCH_DECAP:
    case BENCH_HKDF:
        return wc_MlKemKey_Encapsulate(&sender, ciphertext, secret, &rng);
    case BENCH_RESEED:
        return sys_csrand_get(reseed_material, sizeof(reseed_material));
    case BENCH_VERIFY:
        verified = 0;
        return sign_message();
    case BENCH_ENCRYPT:
    case BENCH_DECRYPT: {
        /* Unique nonce for each operation under this benchmark-only key. */
        for (size_t i = 0; i < sizeof(nonce); i++) {
            if (++nonce[i] != 0) break;
        }
        return operation == BENCH_DECRYPT ? encrypt_message() : 0;
    }
    default:
        return 0;
    }
}

static int run(enum operation operation)
{
    static const byte info[] = "wearable benchmark";

    switch (operation) {
    case BENCH_EMPTY: return 0;
    case BENCH_KEM_KEYGEN: return wc_MlKemKey_MakeKey(&temporary_kem, &rng);
    case BENCH_KEM_IMPORT: return wc_MlKemKey_DecodePublicKey(&temporary_kem, kem_pk, sizeof(kem_pk));
    case BENCH_ENCAP: return wc_MlKemKey_Encapsulate(&sender, ciphertext, secret, &rng);
    case BENCH_DECAP: return wc_MlKemKey_Decapsulate(&receiver, recovered, ciphertext, sizeof(ciphertext));
    case BENCH_DSA_INIT: return wc_MlDsaKey_Init(&temporary_dsa, NULL, INVALID_DEVID);
    case BENCH_DSA_KEYGEN: return wc_MlDsaKey_MakeKey(&temporary_dsa, &rng);
    case BENCH_SIGN: return sign_message();
    case BENCH_VERIFY: return verify_message();
    case BENCH_HKDF: return wc_HKDF(WC_SHA256, secret, sizeof(secret), NULL, 0,
                              info, sizeof(info) - 1, recovered, sizeof(recovered));
    case BENCH_ENCRYPT: return encrypt_message();
    case BENCH_DECRYPT: return decrypt_message();
    case BENCH_RNG_INIT: return wc_InitRng(&temporary_rng);
    case BENCH_RNG_GENERATE: return wc_RNG_GenerateBlock(&rng, recovered, sizeof(recovered));
    case BENCH_ENTROPY: return wearable_crypto_seed(recovered, sizeof(recovered));
    case BENCH_RESEED: return wc_RNG_DRBG_Reseed(&rng, reseed_material, sizeof(reseed_material));
    }
    return -EINVAL;
}

static int validate(enum operation operation)
{
    switch (operation) {
    case BENCH_ENCAP:
        if (wc_MlKemKey_Decapsulate(&receiver, recovered, ciphertext, sizeof(ciphertext))) {
            return -EIO;
        }
        __fallthrough;
    case BENCH_DECAP:
        return memcmp(secret, recovered, sizeof(secret)) ? -EIO : 0;
    case BENCH_SIGN:
        verified = 0;
        if (verify_message()) return -EIO;
        __fallthrough;
    case BENCH_VERIFY:
        return verified == 1 ? 0 : -EIO;
    case BENCH_ENCRYPT:
        if (decrypt_message()) return -EIO;
        __fallthrough;
    case BENCH_DECRYPT:
        return memcmp(message, decrypted, sizeof(message)) ? -EIO : 0;
    default:
        return 0;
    }
}

static void wipe(void *buffer, size_t length)
{
    volatile byte *p = buffer;
    while (length--) *p++ = 0;
}

int main(void)
{
    const enum operation operation = CONFIG_WEARABLE_BENCH_OPERATION;
    int ret = measurement_gpio_init();
    if (ret < 0) return ret;
    measurement_gpio_set(MEASUREMENT_INIT, true);
    ret = setup();
    measurement_gpio_set(MEASUREMENT_INIT, false);
    if (ret) {
        printk("benchmark setup error=%d\n", ret);
        return ret;
    }

    unsigned failures = 0;
    unsigned attempts = 0;
    for (unsigned i = 0; i < CONFIG_WEARABLE_BENCH_WARMUP + CONFIG_WEARABLE_BENCH_ITERATIONS; i++) {
        bool measured = i >= CONFIG_WEARABLE_BENCH_WARMUP;
        k_msleep(CONFIG_WEARABLE_BENCH_IDLE_MS);
        ret = prepare(operation);
        if (ret) {
            wipe(reseed_material, sizeof(reseed_material));
            printk("benchmark preparation error=%d iteration=%u\n", ret, i);
            break;
        }
        if (measured) {
            measurement_gpio_set(MEASUREMENT_CRYPTO, true);
            attempts++;
        }
        int operation_status = run(operation);
        if (measured) measurement_gpio_set(MEASUREMENT_CRYPTO, false);
        ret = operation_status ? operation_status : validate(operation);
        if (operation == BENCH_KEM_IMPORT || operation == BENCH_KEM_KEYGEN) wc_MlKemKey_Free(&temporary_kem);
        if (operation == BENCH_DSA_KEYGEN || (operation == BENCH_DSA_INIT && !operation_status)) {
            wc_MlDsaKey_Free(&temporary_dsa);
        }
        if (operation == BENCH_RNG_INIT && !operation_status) wc_FreeRng(&temporary_rng);
        wipe(secret, sizeof(secret));
        wipe(recovered, sizeof(recovered));
        wipe(decrypted, sizeof(decrypted));
        wipe(reseed_material, sizeof(reseed_material));
        if (ret) {
            failures += measured;
            printk("benchmark operation error=%d iteration=%u\n", ret, i);
            break;
        }
    }
    wc_MlKemKey_Free(&receiver);
    wc_MlKemKey_Free(&sender);
    wc_MlDsaKey_Free(&signer);
    wc_MlDsaKey_Free(&verifier);
    wc_FreeRng(&rng);
    wipe(key, sizeof(key));
    if (!ret) {
        measurement_gpio_set(MEASUREMENT_BLE_SUBMIT, true);
        k_msleep(20);
        measurement_gpio_set(MEASUREMENT_BLE_SUBMIT, false);
    }
    printk("primitive=%d attempts=%u failures=%u status=%d\n",
           operation, attempts, failures, ret);
    return ret;
}
