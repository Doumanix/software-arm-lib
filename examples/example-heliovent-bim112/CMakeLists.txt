cmake_minimum_required(VERSION 3.28)

# LPC1115 build of the Helios/Vallox ventilation example (preset arm), configurations Debug and Release of the
# MCUXpresso project (.cproject): same sources, definitions and memory layout (flash 0x0 up to 0xE900).
# The configurations "Flashstart 0x7000 Debug" and "Flashstart 0x3000 Release" of the .cproject have the same
# definitions, only another flash start; they are not built here.

project(example-heliovent-bim112 LANGUAGES C CXX ASM VERSION 0.2)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Toolchain file is set in CMakePresets.json or on command line
if(NOT CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "${PROJECT_NAME} needs the arm-none-eabi toolchain (preset arm)")
endif()
set(SBLPC_DIR "${CMAKE_CURRENT_LIST_DIR}/../../vendor/CMSIS_CORE_LPC11xx" CACHE PATH
    "Path to the 'CMSIS_CORE_LPC11xx' directory")
set(SBLIB_PATH "${CMAKE_CURRENT_LIST_DIR}/../../sblib" CACHE PATH "Path to the sblib project")
if(NOT EXISTS "${SBLPC_DIR}")
    message(FATAL_ERROR "CMSIS_CORE_LPC11xx project not found. Check setting of SBLPC_DIR (${SBLPC_DIR})")
endif()
if(NOT EXISTS "${SBLIB_PATH}")
    message(FATAL_ERROR "sblib project not found. Check setting of SBLIB_PATH (${SBLIB_PATH})")
endif()
set(_lpc11xxDir "${CMAKE_CURRENT_LIST_DIR}/../../lpc11xx")

set(TARGET_ARM ${PROJECT_NAME}_arm)
add_executable(${TARGET_ARM}
    src/app_heliovent.cpp
    src/app_main.cpp
)
target_include_directories(${TARGET_ARM} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/inc)
add_subdirectory(${SBLIB_PATH} sblib)
add_subdirectory(${SBLPC_DIR} CMSIS_CORE_LPC11xx)
# sblib_arm brings __USE_CMSIS=CMSIS_CORE_LPC11xx, __NEWLIB__ and CORE_M0. Debug links sblib_arm_og (-Og) as the
# MCUXpresso project sblib/Debug; with the -O0 sblib the Debug image does not fit into the flash.
target_link_libraries(${TARGET_ARM} PRIVATE
    $<IF:$<CONFIG:Debug>,sblib_arm_og,sblib_arm>
    CMSIS_CORE_LPC11xx_arm
)
# TE4: build variable controller_type of the .cproject
target_compile_definitions(${TARGET_ARM} PRIVATE
    TE4
    CPP_USE_HEAP
    __LPC11XX__
    $<$<CONFIG:Release>:NDEBUG>
    $<$<CONFIG:Debug>:DEBUG>
)

include(${_lpc11xxDir}/lpc11xx_firmware.cmake)

# Start-up code, linker script (flash 0x0 up to 0xE900 as SB_FLASH_END of the .cproject), map, HEX, BIN and
# image check (sb_lpc11xx_check_image(): vector table checksum, word at 0x2FC)
sb_lpc11xx_firmware(${TARGET_ARM} 0xE900)
