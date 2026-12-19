cmake_minimum_required(VERSION 3.13)

# PICO_SDK_PATH must point at a checkout of the Raspberry Pi Pico SDK.
include(pico_sdk_import.cmake)

project(abyssal_balance C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

add_executable(abyssal_balance
    main.c
    lcd_driver.c
    rfid_driver.c
    potentiometer.c
)

target_compile_options(abyssal_balance PRIVATE -Wall -Wextra)

target_link_libraries(abyssal_balance
    pico_stdlib
    hardware_adc
    hardware_i2c
    hardware_pwm
    hardware_spi
)

# Logs and the OCR protocol go over USB serial, not the UART pins.
pico_enable_stdio_usb(abyssal_balance 1)
pico_enable_stdio_uart(abyssal_balance 0)

# Also produce abyssal_balance.uf2 for drag-and-drop flashing.
pico_add_extra_outputs(abyssal_balance)
