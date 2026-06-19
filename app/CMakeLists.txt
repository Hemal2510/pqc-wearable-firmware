cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(pqc_wearable_firmware)

target_include_directories(app PRIVATE include)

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
)