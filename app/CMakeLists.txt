cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(pqc_wearable_firmware)

# ─── wolfSSL Integration ──────────────────
set(WOLFSSL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../wolfssl)

# Tell wolfSSL to use our user_settings.h
target_compile_definitions(app PRIVATE
    WOLFSSL_USER_SETTINGS
)

# Add wolfSSL include paths
target_include_directories(app PRIVATE
    include
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${WOLFSSL_DIR}
    ${WOLFSSL_DIR}/wolfssl
)

# ─── App + wolfSSL Sources ────────────────
target_sources(app PRIVATE
    src/main.c
    src/tasks.c
    src/gpio_manager.c
    src/uart_manager.c
    src/spi_manager.c
    src/i2c_manager.c
    src/interrupt_manager.c
    src/timer_manager.c
    src/ble_manager.c
    src/sensor_manager.c
    src/crypto_manager.c
    src/max30102.c
    src/fpga_bridge.c
    src/ntt_accelerator.c
    src/nvs_manager.c
    src/dtls_transport.c

    # ─── wolfSSL Crypto Core ──────────────
    ${WOLFSSL_DIR}/wolfcrypt/src/wc_mlkem.c
    ${WOLFSSL_DIR}/wolfcrypt/src/wc_mlkem_poly.c
    ${WOLFSSL_DIR}/wolfcrypt/src/wc_mldsa.c
    ${WOLFSSL_DIR}/wolfcrypt/src/sha3.c
    ${WOLFSSL_DIR}/wolfcrypt/src/sha256.c
    ${WOLFSSL_DIR}/wolfcrypt/src/sha512.c
    ${WOLFSSL_DIR}/wolfcrypt/src/hash.c
    ${WOLFSSL_DIR}/wolfcrypt/src/hmac.c
    ${WOLFSSL_DIR}/wolfcrypt/src/kdf.c
    ${WOLFSSL_DIR}/wolfcrypt/src/random.c
    ${WOLFSSL_DIR}/wolfcrypt/src/memory.c
    ${WOLFSSL_DIR}/wolfcrypt/src/wc_port.c
    ${WOLFSSL_DIR}/wolfcrypt/src/error.c
    ${WOLFSSL_DIR}/wolfcrypt/src/coding.c
    ${WOLFSSL_DIR}/wolfcrypt/src/chacha.c
    ${WOLFSSL_DIR}/wolfcrypt/src/poly1305.c
    ${WOLFSSL_DIR}/wolfcrypt/src/aes.c
    ${WOLFSSL_DIR}/wolfcrypt/src/misc.c
    ${WOLFSSL_DIR}/wolfcrypt/src/sp_int.c
    ${WOLFSSL_DIR}/wolfcrypt/src/sp_cortexm.c
    ${WOLFSSL_DIR}/wolfcrypt/src/asn.c
    ${WOLFSSL_DIR}/wolfcrypt/src/signature.c

    # ─── wolfSSL TLS/DTLS ─────────────────
    ${WOLFSSL_DIR}/src/ssl.c
    ${WOLFSSL_DIR}/src/ssl_sess.c
    ${WOLFSSL_DIR}/src/ssl_crypto.c
    ${WOLFSSL_DIR}/src/tls.c
    ${WOLFSSL_DIR}/src/tls13.c
    ${WOLFSSL_DIR}/src/dtls.c
    ${WOLFSSL_DIR}/src/dtls13.c
    ${WOLFSSL_DIR}/src/keys.c
    ${WOLFSSL_DIR}/src/internal.c
    ${WOLFSSL_DIR}/src/wolfio.c
    
    ${WOLFSSL_DIR}/wolfcrypt/src/ecc.c
)