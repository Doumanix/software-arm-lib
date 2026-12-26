cmake_minimum_required(VERSION 3.28)

# SYSTEM B device (mask 07B0h) on the RP2350 for ETS download tests: four 1 bit communication objects,
# objects 0 and 1 are echoed to objects 2 and 3, output on UART1. Persistence with a MemMapper in the flash
# like rp2350-bcu-types. See src/app_main.cpp and README.md.

set(SBLIB_MCU "RP2350" CACHE STRING "Target microcontroller")
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/rp2350/pico_sdk_setup.cmake)

project(rp2350-systemb-ets LANGUAGES C CXX ASM VERSION 1.0)

set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Identity of the device, should match the ETS product
set(SYSTEMB_ETS_MANUFACTURER "0x004C" CACHE STRING "Manufacturer ID passed to bcu.begin()")
set(SYSTEMB_ETS_DEVICE_TYPE "0xF7B0" CACHE STRING "Device type (application number) passed to bcu.begin()")
set(SYSTEMB_ETS_APP_VERSION "1" CACHE STRING "Application version passed to bcu.begin()")
# Optional hardware type (PID_HARDWARE_TYPE of the device object): 6 octets as 12 hexadecimal digits, passed to
# bcu.setHardwareType(). Empty (default) leaves the hardware type as it is.
set(SYSTEMB_ETS_HARDWARE_TYPE "" CACHE STRING "Hardware type, 12 hexadecimal digits, empty: not set")
if(NOT SYSTEMB_ETS_HARDWARE_TYPE STREQUAL "")
    string(LENGTH "${SYSTEMB_ETS_HARDWARE_TYPE}" _hardware_type_length)
    if(NOT SYSTEMB_ETS_HARDWARE_TYPE MATCHES "^[0-9A-Fa-f]+$" OR NOT _hardware_type_length EQUAL 12)
        message(FATAL_ERROR "SYSTEMB_ETS_HARDWARE_TYPE (${SYSTEMB_ETS_HARDWARE_TYPE}) must be empty or 12 hexadecimal digits")
    endif()
    string(REGEX REPLACE "([0-9A-Fa-f][0-9A-Fa-f])" "0x\\1," _hardware_type_octets "${SYSTEMB_ETS_HARDWARE_TYPE}")
    string(REGEX REPLACE ",$" "" _hardware_type_octets "${_hardware_type_octets}")
endif()

pico_sdk_init()

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../sblib sblib)

set(TARGET ${PROJECT_NAME})
add_executable(${TARGET} src/app_main.cpp)
target_link_libraries(${TARGET} PRIVATE pico_stdlib sblib_rp2350)
target_compile_definitions(${TARGET} PRIVATE
    SYSTEMB_ETS_MANUFACTURER=${SYSTEMB_ETS_MANUFACTURER}
    SYSTEMB_ETS_DEVICE_TYPE=${SYSTEMB_ETS_DEVICE_TYPE}
    SYSTEMB_ETS_APP_VERSION=${SYSTEMB_ETS_APP_VERSION}
    PICO_DEFAULT_UART=1
    PICO_DEFAULT_UART_TX_PIN=8
    PICO_DEFAULT_UART_RX_PIN=9
)
if(NOT SYSTEMB_ETS_HARDWARE_TYPE STREQUAL "")
    target_compile_definitions(${TARGET} PRIVATE "SYSTEMB_ETS_HARDWARE_TYPE_OCTETS=${_hardware_type_octets}")
endif()
pico_enable_stdio_uart(${TARGET} 1)
pico_enable_stdio_usb(${TARGET} 0)

# The Pico SDK toolchain does not set CMAKE_SIZE; look for size next to the compiler.
if(NOT CMAKE_SIZE)
    get_filename_component(_toolchain_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    find_program(CMAKE_SIZE NAMES arm-none-eabi-size HINTS "${_toolchain_bin}" NO_DEFAULT_PATH REQUIRED)
endif()

# ELF, BIN, HEX without picotool (UF2 needs picotool and is not required for SWD flashing)
add_custom_command(TARGET ${TARGET} POST_BUILD
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${TARGET}>
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${TARGET}> $<TARGET_FILE_DIR:${TARGET}>/${TARGET}.bin
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${TARGET}> $<TARGET_FILE_DIR:${TARGET}>/${TARGET}.hex
    VERBATIM
)
