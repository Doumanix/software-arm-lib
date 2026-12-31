cmake_minimum_required(VERSION 3.28)

# Build check of the forwarding core on the RP2350: a BCU1 with the bus hooks of a coupler that links sbfwd and
# sbfwd_tp, two TP ports and their forwarding. The line is a second bus of the sblib (SBLIB_BUS_COUNT 2, bus 1 on the
# pins of line B); the preset rp2350-pico2-3-lines builds it with a third bus (SBLIB_BUS_COUNT 3). It is built, not run
# on a device. The RAM check after linking (cmake/rp2350/sblib_ram_check.cmake) follows the acknowledge filter of the
# TP port into sbfwd and the interrupts of the further buses and fails the build if a function of that interrupt path
# lies in the flash.

set(SBLIB_MCU "RP2350" CACHE STRING "Target microcontroller")
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/rp2350/pico_sdk_setup.cmake)

project(rp2350-coupler-link LANGUAGES C CXX ASM VERSION 1.0)

set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

pico_sdk_init()

# The bus hooks that sbfwd_tp needs, set before the sblib is added
set(SBLIB_BUS_ACK_FILTER ON CACHE BOOL "Acknowledge filter and receive queue of a coupler")
set(SBLIB_BUS_SEND_RESULT ON CACHE BOOL "Result of the sending processes")
set(SBLIB_BUS_SEND_KEEP_SOURCE ON CACHE BOOL "Send with the sender address of the frame")
# The line is bus 1 of the device; 3 with the preset rp2350-pico2-3-lines
set(SBLIB_BUS_COUNT 2 CACHE STRING "Number of buses of the device")

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../sblib sblib)
set(SBFWD_SBLIB_TARGET sblib_rp2350)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../sbfwd sbfwd)

set(TARGET ${PROJECT_NAME})
add_executable(${TARGET} src/app_main.cpp)
target_link_libraries(${TARGET} PRIVATE pico_stdlib sbfwd_tp sbfwd sblib_rp2350)
pico_enable_stdio_uart(${TARGET} 0)
pico_enable_stdio_usb(${TARGET} 0)

if(NOT CMAKE_SIZE)
    get_filename_component(_toolchain_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    find_program(CMAKE_SIZE NAMES arm-none-eabi-size HINTS "${_toolchain_bin}" NO_DEFAULT_PATH REQUIRED)
endif()
add_custom_command(TARGET ${TARGET} POST_BUILD
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${TARGET}>
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${TARGET}> $<TARGET_FILE_DIR:${TARGET}>/${TARGET}.bin
    VERBATIM
)
