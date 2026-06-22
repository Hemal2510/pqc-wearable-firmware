#ifndef USER_SETTINGS_H
#define USER_SETTINGS_H

/* ─── Zephyr Integration ─────────────────── */
#define WOLFSSL_ZEPHYR
#define SINGLE_THREADED
#define WOLFSSL_SMALL_STACK
#define WOLFSSL_SMALL_STACK_CACHE

/* ─── DTLS ───────────────────────────────── */
#define WOLFSSL_DTLS
#define WOLFSSL_DTLS13
#define WOLFSSL_TLS13

/* ─── PQC — ML-KEM (Kyber) ──────────────── */
#define WOLFSSL_HAVE_MLKEM
#define WOLFSSL_WC_MLKEM
#define WOLFSSL_MLKEM_KYBER
#define WOLFSSL_KYBER768

/* ─── PQC — ML-DSA (Dilithium) ──────────── */
#define WOLFSSL_HAVE_MLDSA
#define WOLFSSL_WC_MLDSA
#define WOLFSSL_MLDSA_LEVEL3

/* ─── Hash / SHA ─────────────────────────── */
#define HAVE_SHA256
#define HAVE_SHA384
#define HAVE_SHA512
#define WOLFSSL_SHA3
#define WOLFSSL_SHAKE128
#define WOLFSSL_SHAKE256

/* ─── Cipher Suites ──────────────────────── */
#define HAVE_CHACHA
#define HAVE_POLY1305
#define HAVE_AESGCM
#define WOLFSSL_AES_128
#define BUILD_TLS_AES_128_GCM_SHA256
#define BUILD_TLS_CHACHA20_POLY1305_SHA256

/* ─── TLS Extensions ─────────────────────── */
#define HAVE_TLS_EXTENSIONS
#define HAVE_SUPPORTED_CURVES
#define HAVE_SNI
#define HAVE_HKDF

/* ─── IO ─────────────────────────────────── */
#define WOLFSSL_NO_SOCK
#define WOLFSSL_USER_IO

/* ─── Memory ─────────────────────────────── */
#define WOLFSSL_SMALL_STACK

/* ─── Disable Unused Features ────────────── */
#define NO_RSA
#define NO_DH
#define NO_DSA
#define NO_RC4
#define NO_MD4
#define NO_MD5
#define NO_OLD_TLS
#define NO_PSK
#define NO_PWDBASED

/* ─── ECC (needed for TLS cipher suite selection) ── */
#define HAVE_ECC
#define ECC_SHAMIR
#define HAVE_ECC_KEY_IMPORT
#define HAVE_ECC_KEY_EXPORT
#define HAVE_ECC_SIGN
#define HAVE_ECC_VERIFY

/* ─── DTLS 1.3 Cookie ────────────────────── */
#define WOLFSSL_SEND_HRR_COOKIE


#define WOLFSSL_MLDSA_SIGNING

/* ─── Debugging ──────────────────────────── */
#ifdef CONFIG_LOG
    #define WOLFSSL_LOG_PRINTF
#endif

#endif /* USER_SETTINGS_H */