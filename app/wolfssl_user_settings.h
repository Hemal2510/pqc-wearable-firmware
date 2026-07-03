/* ─── wolfssl_user_settings.h ───────────────
 * PQC Wearable Firmware - wolfSSL Configuration
 * Target: nRF5340 / Zephyr RTOS
 */

#ifndef WOLFSSL_USER_SETTINGS_H
#define WOLFSSL_USER_SETTINGS_H

/* ─── Zephyr Integration ─────────────────── */
#define WOLFSSL_ZEPHYR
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

/* ─── Cipher Suite ───────────────────────── */
#define HAVE_CHACHA
#define HAVE_POLY1305
#define HAVE_AESGCM
#define HAVE_SHA256
#define HAVE_SHA384
#define HAVE_SHA3
#define HAVE_HKDF

/* ─── TLS Extensions ─────────────────────── */
#define HAVE_TLS_EXTENSIONS
#define HAVE_SUPPORTED_CURVES
#define HAVE_SNI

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
#define WOLFSSL_NO_SOCK

/* ─── Debugging ──────────────────────────── */
#ifdef CONFIG_LOG
    #define WOLFSSL_LOG_PRINTF
#endif

#endif /* WOLFSSL_USER_SETTINGS_H */