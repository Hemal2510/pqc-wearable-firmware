#ifndef USER_SETTINGS_H
#define USER_SETTINGS_H

/* ─── Platform ───────────────────────────── */
#define WOLFSSL_ZEPHYR
#define SINGLE_THREADED
#define WOLFSSL_GENERAL_ALIGNMENT 4
#define SIZEOF_LONG_LONG 8
#define BENCH_EMBEDDED
#define NO_FILESYSTEM
#define NO_WRITEV
#define WOLFSSL_USER_IO
#define WOLFSSL_NO_SOCK

/* ─── TLS/DTLS ───────────────────────────── */
#define WOLFSSL_TLS13
#define WOLFSSL_DTLS
#define WOLFSSL_DTLS13
#define WOLFSSL_SEND_HRR_COOKIE
#define NO_OLD_TLS
#define HAVE_TLS_EXTENSIONS
#define HAVE_SUPPORTED_CURVES
#define HAVE_SNI
#define HAVE_HKDF
#define SMALL_SESSION_CACHE
#define HAVE_SESSION_TICKET

/* ─── PQC ML-KEM (Kyber) ─────────────────── */
#define WOLFSSL_HAVE_MLKEM
#define WOLFSSL_WC_MLKEM
#define WOLFSSL_MLKEM_KYBER
#define WOLFSSL_KYBER768
#define WOLFSSL_SHAKE128
#define WOLFSSL_SHAKE256

/* ─── PQC ML-DSA (Dilithium) ─────────────── */
#define WOLFSSL_HAVE_MLDSA
#define WOLFSSL_WC_MLDSA
#define WOLFSSL_MLDSA_LEVEL3
#define WOLFSSL_MLDSA_NO_CTX

/* ─── ECC ────────────────────────────────── */
#define HAVE_ECC
#define ECC_USER_CURVES
#define ECC_TIMING_RESISTANT
#define WOLFSSL_HAVE_SP_ECC
#define WOLFSSL_SP_SMALL

/* ─── Hash ───────────────────────────────── */
#define HAVE_SHA256
#define WOLFSSL_SHA384
#define WOLFSSL_SHA512
#define WOLFSSL_SHA3

/* ─── Ciphers ────────────────────────────── */
#define HAVE_CHACHA
#define HAVE_POLY1305
#define HAVE_ONE_TIME_AUTH
#define HAVE_AESGCM
#define HAVE_AES_CBC
#define GCM_SMALL
#define WOLFSSL_AES_DIRECT
#define WOLFSSL_CMAC


/* ─── Math ───────────────────────────────── */
#define WOLFSSL_SP_MATH
#define WOLFSSL_HAVE_SP_ECC
#define WOLFSSL_SP_SMALL

/* ─── Time ───────────────────────────────── */
#define WOLFSSL_USER_CURRTIME
#define USER_TICKS
#define NO_ASN_TIME

/* ─── Disable Unused ─────────────────────── */
#define NO_RSA
#define NO_DH
#define NO_DSA
#define NO_RC4
#define NO_MD4
#define NO_MD5
#define NO_DES3
#define NO_PSK
#define NO_PWDBASED

/* ─── RNG ────────────────────────────────── */
#define HAVE_HASHDRBG
#ifndef __ASSEMBLER__
int wearable_crypto_seed(unsigned char *output, unsigned int size);
#define CUSTOM_RAND_GENERATE_SEED wearable_crypto_seed
#endif



/* ─── Debugging ──────────────────────────── */
#ifdef CONFIG_WOLFSSL_DEBUG
    #define DEBUG_WOLFSSL
#else
    #define NO_ERROR_STRINGS
#endif

#endif /* USER_SETTINGS_H */

