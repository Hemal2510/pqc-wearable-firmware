cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(pqc_wearable_firmware)

# ==========================================================
# wolfSSL
# ==========================================================
set(wolfssl_default "${CMAKE_CURRENT_SOURCE_DIR}/../wolfssl")
if(DEFINED ENV{WOLFSSL_DIR})
    set(wolfssl_default "$ENV{WOLFSSL_DIR}")
endif()
set(WOLFSSL_DIR "${wolfssl_default}" CACHE PATH "wolfSSL 5.9.1 source tree")
find_package(Git REQUIRED)
file(STRINGS "${WOLFSSL_DIR}/wolfssl/version.h" wolfssl_version REGEX "^#define LIBWOLFSSL_VERSION_STRING")
if(NOT wolfssl_version MATCHES "\"5[.]9[.]1\"")
    message(FATAL_ERROR "Expected wolfSSL v5.9.1-stable. Set WOLFSSL_DIR to a pristine source tree.")
endif()
set(hook_source "${WOLFSSL_DIR}/wolfcrypt/src/wc_mlkem_poly.c")
set(hook_stage "${CMAKE_CURRENT_BINARY_DIR}/wolfssl-hook")
set(hook_output "${hook_stage}/wolfcrypt/src/wc_mlkem_poly.c")
set(hook_patch "${CMAKE_CURRENT_SOURCE_DIR}/../patches/wc_mlkem_poly_fpga_hook.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${hook_patch}")
configure_file("${hook_source}" "${hook_output}" COPYONLY)
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${CMAKE_CURRENT_BINARY_DIR}"
            "${GIT_EXECUTABLE}" apply --whitespace=nowarn "${hook_patch}"
    WORKING_DIRECTORY "${hook_stage}"
    COMMAND_ERROR_IS_FATAL ANY
)
file(STRINGS "${hook_output}" hook_sites REGEX "fpga_mlkem_enabled[(][)] && fpga_mlkem_")
list(LENGTH hook_sites hook_site_count)
if(NOT hook_site_count EQUAL 2)
    message(FATAL_ERROR "Expected both FPGA hook sites in the staged wolfSSL source")
endif()

# Tell wolfSSL to use our custom configuration
target_compile_definitions(app PRIVATE
    WOLFSSL_USER_SETTINGS
    USE_FPGA_NTT
    MLKEM_FPGA_TEST
)

# Include directories
target_compile_definitions_ifdef(CONFIG_WEARABLE_FPGA_FUSED_DEC app PRIVATE USE_FPGA_POLY_DOT)

set(mlkem_api_source "${WOLFSSL_DIR}/wolfcrypt/src/wc_mlkem.c")
if(CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE)
    set(mlkem_api_stage "${CMAKE_CURRENT_BINARY_DIR}/wolfssl-api")
    set(mlkem_api_output "${mlkem_api_stage}/wolfcrypt/src/wc_mlkem.c")
    set(mlkem_api_patch "${CMAKE_CURRENT_SOURCE_DIR}/../patches/wc_mlkem_public_cache.patch")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${mlkem_api_patch}")
    configure_file("${mlkem_api_source}" "${mlkem_api_output}" COPYONLY)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${CMAKE_CURRENT_BINARY_DIR}"
                "${GIT_EXECUTABLE}" apply --whitespace=nowarn "${mlkem_api_patch}"
        WORKING_DIRECTORY "${mlkem_api_stage}"
        COMMAND_ERROR_IS_FATAL ANY
    )
    target_compile_definitions(app PRIVATE WEARABLE_MLKEM_PUBLIC_CACHE WOLFSSL_MLKEM_CACHE_A)
    target_sources(app PRIVATE src/mlkem_public_cache.c)
    set(mlkem_api_source "${mlkem_api_output}")
endif()
target_sources_ifdef(CONFIG_WEARABLE_MLKEM_CACHE_BENCH app PRIVATE src/mlkem_cache_bench.c)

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
    src/main.c


     # Core Managers
     
    src/gpio_manager.c
    src/spi_manager.c
    src/i2c_manager.c
    src/interrupt_manager.c
    src/timer_manager.c

    src/max30102.c
    src/sensor_manager.c

    src/crypto_manager.c
    # src/dtls_transport.c
    src/nvs_manager.c

    src/tasks.c

    src/fpga_bridge.c
    src/fpga_timing.c
    src/ntt_accelerator.c
    src/fpga_mlkem_hook.c
    src/mlkem_fpga_test.c
    src/ble_manager.c
    src/fpga_clock_sweep.c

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

    "${hook_output}"
    "${mlkem_api_source}"

    ${WOLFSSL_DIR}/wolfcrypt/src/wc_mldsa.c

    ${WOLFSSL_DIR}/wolfcrypt/src/chacha.c
    ${WOLFSSL_DIR}/wolfcrypt/src/poly1305.c
    ${WOLFSSL_DIR}/wolfcrypt/src/chacha20_poly1305.c
    ${WOLFSSL_DIR}/wolfcrypt/src/hmac.c
)

target_sources_ifdef(CONFIG_SERIAL app PRIVATE src/uart_manager.c)
target_sources_ifdef(CONFIG_WEARABLE_MEASUREMENT app PRIVATE src/measurement_gpio.c)
