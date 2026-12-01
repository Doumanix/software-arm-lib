cmake_minimum_required(VERSION 3.28)

# SHT4x and SGP4x measurement example for the LPC1115 (preset arm) and the RP2350 (preset rp2350-pico2, Pico 2
# board of the sblib). Both builds use the same src/main.cpp, the output is selected there by the platform of the sblib.
#   LPC1115: sblib_arm, start-up code and linker script by sb_lpc11xx_firmware() (lpc11xx/lpc11xx_firmware.cmake)
#   RP2350:  sblib_rp2350, Pico SDK stdio on UART1 (TX GPIO8, RX GPIO9, 115200 8N1)

set(SBLIB_MCU "LPC1115" CACHE STRING "Target microcontroller (LPC1115, RP2350)")
set_property(CACHE SBLIB_MCU PROPERTY STRINGS LPC1115 RP2350)
if(NOT SBLIB_MCU MATCHES "^(LPC1115|RP2350)$")
    message(FATAL_ERROR "Unknown SBLIB_MCU '${SBLIB_MCU}'. Valid values: LPC1115, RP2350")
endif()
if(SBLIB_MCU STREQUAL "RP2350")
    include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/rp2350/pico_sdk_setup.cmake)
endif()

project(example-i2c-sht4x-sgp4x LANGUAGES C CXX ASM VERSION 1.0)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(SBLIB_PATH "${CMAKE_CURRENT_LIST_DIR}/../../sblib" CACHE PATH "Path to the sblib project")
if(NOT EXISTS "${SBLIB_PATH}")
    message(FATAL_ERROR "sblib project not found. Check setting of SBLIB_PATH (${SBLIB_PATH})")
endif()

set(TARGET ${PROJECT_NAME})

if(SBLIB_MCU STREQUAL "RP2350")
    pico_sdk_init()
    add_subdirectory(${SBLIB_PATH} sblib)

    add_executable(${TARGET} src/main.cpp)
    target_link_libraries(${TARGET} PRIVATE pico_stdlib sblib_rp2350)
    target_compile_definitions(${TARGET} PRIVATE
        EXAMPLE_VERSION="${PROJECT_VERSION}"
        PICO_DEFAULT_UART=1
        PICO_DEFAULT_UART_TX_PIN=8
        PICO_DEFAULT_UART_RX_PIN=9
    )
    pico_enable_stdio_uart(${TARGET} 1)
    pico_enable_stdio_usb(${TARGET} 0)

    # The Pico SDK toolchain does not set CMAKE_SIZE; look for size next to the compiler.
    if(NOT CMAKE_SIZE)
        get_filename_component(_toolchain_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        find_program(CMAKE_SIZE NAMES arm-none-eabi-size HINTS "${_toolchain_bin}" NO_DEFAULT_PATH REQUIRED)
    endif()

    # ELF, BIN without picotool (UF2 needs picotool and is not required for SWD flashing)
    add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${TARGET}>
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${TARGET}> $<TARGET_FILE_DIR:${TARGET}>/${TARGET}.bin
        VERBATIM
    )
    return()
endif()

# LPC1115
# Toolchain file is set in CMakePresets.json or on command line
if(NOT CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "SBLIB_MCU=LPC1115 needs the arm-none-eabi toolchain (preset arm)")
endif()
set(SBLPC_DIR "${CMAKE_CURRENT_LIST_DIR}/../../vendor/CMSIS_CORE_LPC11xx" CACHE PATH
    "Path to the 'CMSIS_CORE_LPC11xx' directory")
if(NOT EXISTS "${SBLPC_DIR}")
    message(FATAL_ERROR "CMSIS_CORE_LPC11xx project not found. Check setting of SBLPC_DIR (${SBLPC_DIR})")
endif()
set(_lpc11xxDir "${CMAKE_CURRENT_LIST_DIR}/../../lpc11xx")

set(TARGET_ARM ${TARGET}_arm)
add_executable(${TARGET_ARM}
    src/main.cpp
)
add_subdirectory(${SBLIB_PATH} sblib)
add_subdirectory(${SBLPC_DIR} CMSIS_CORE_LPC11xx)
target_link_libraries(${TARGET_ARM} PRIVATE sblib_arm CMSIS_CORE_LPC11xx_arm)
target_compile_definitions(${TARGET_ARM} PRIVATE
    __LPC11XX__
    EXAMPLE_VERSION="${PROJECT_VERSION}"
    $<$<CONFIG:Release>:NDEBUG>
    $<$<CONFIG:Debug>:DEBUG>
)

include(${_lpc11xxDir}/lpc11xx_firmware.cmake)

# Start-up code, linker script (flash 0x0 up to 0xF000), map, HEX, BIN and image check
sb_lpc11xx_firmware(${TARGET_ARM} 0xF000)
