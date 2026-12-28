cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(pqc_wearable_firmware)

# ==========================================================
# wolfSSL
# ==========================================================
set(WOLFSSL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../wolfssl" CACHE PATH "wolfSSL source checkout")

# Tell wolfSSL to use our custom configuration
target_compile_definitions(app PRIVATE
    WOLFSSL_USER_SETTINGS
)

# Include directories
target_include_directories(app PRIVATE
    include
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${WOLFSSL_DIR}
    ${WOLFSSL_DIR}/wolfssl
)

# ==========================================================
# Application Sources
# ==========================================================
target_sources(app PRIVATE
    src/crypto_entropy.c
    src/report_kdf.c

    # wolfSSL
    ${WOLFSSL_DIR}/wolfcrypt/src/random.c
    ${WOLFSSL_DIR}/wolfcrypt/src/sha256.c
    ${WOLFSSL_DIR}/wolfcrypt/src/memory.c
    ${WOLFSSL_DIR}/wolfcrypt/src/sha512.c
    ${WOLFSSL_DIR}/wolfcrypt/src/aes.c
    ${WOLFSSL_DIR}/wolfcrypt/src/chacha.c
    ${WOLFSSL_DIR}/wolfcrypt/src/poly1305.c
    ${WOLFSSL_DIR}/wolfcrypt/src/hmac.c
    ${WOLFSSL_DIR}/wolfcrypt/src/sha.c
    ${WOLFSSL_DIR}/wolfcrypt/src/sha3.c
    ${WOLFSSL_DIR}/wolfcrypt/src/hash.c

    ${WOLFSSL_DIR}/wolfcrypt/src/wc_mlkem_poly.c
    ${WOLFSSL_DIR}/wolfcrypt/src/wc_mlkem.c

    ${WOLFSSL_DIR}/wolfcrypt/src/wc_mldsa.c

    ${WOLFSSL_DIR}/wolfcrypt/src/chacha.c
    ${WOLFSSL_DIR}/wolfcrypt/src/poly1305.c
    ${WOLFSSL_DIR}/wolfcrypt/src/chacha20_poly1305.c
    ${WOLFSSL_DIR}/wolfcrypt/src/hmac.c
)
if(CONFIG_WEARABLE_CRYPTO_BENCHMARK)
    target_sources(app PRIVATE src/crypto_benchmark.c)
else()
    target_sources(app PRIVATE
        src/main.c
        src/gpio_manager.c
        src/i2c_manager.c
        src/interrupt_manager.c
        src/timer_manager.c
        src/max30102.c
        src/sensor_manager.c
        src/crypto_manager.c
        src/nvs_manager.c
        src/tasks.c
        src/ble_manager.c
    )
    target_sources_ifdef(CONFIG_WEARABLE_FPGA_BRINGUP app PRIVATE
        src/spi_manager.c
        src/fpga_bridge.c
        src/ntt_accelerator.c
    )
    target_sources_ifdef(CONFIG_SERIAL app PRIVATE src/uart_manager.c)
endif()
target_sources_ifdef(CONFIG_WEARABLE_MEASUREMENT app PRIVATE src/measurement_gpio.c)
target_compile_definitions(app PRIVATE
    $<$<BOOL:${CONFIG_WEARABLE_MLKEM_MATRIX_CACHE}>:WOLFSSL_MLKEM_CACHE_A>
    $<$<BOOL:${CONFIG_WEARABLE_MLDSA_MATRIX_CACHE}>:WC_MLDSA_CACHE_MATRIX_A>
)
if(CONFIG_WEARABLE_MLKEM_THUMB2)
    set(mlkem_thumb2 ${WOLFSSL_DIR}/wolfcrypt/src/port/arm/thumb2-mlkem-asm_c.c)
    target_sources(app PRIVATE ${mlkem_thumb2})
    set_source_files_properties(
        ${WOLFSSL_DIR}/wolfcrypt/src/wc_mlkem.c
        ${WOLFSSL_DIR}/wolfcrypt/src/wc_mlkem_poly.c
        ${mlkem_thumb2}
        PROPERTIES COMPILE_DEFINITIONS "WOLFSSL_ARMASM;WOLFSSL_ARMASM_THUMB2;WOLFSSL_ARMASM_INLINE"
    )
endif()
target_sources_ifdef(CONFIG_WEARABLE_MLKEM_RESIDENT_IMPORT app PRIVATE src/resident_mlkem.c)
