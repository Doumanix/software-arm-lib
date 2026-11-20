cmake_minimum_required(VERSION 3.28)
project(example-serial-soft_uart LANGUAGES CXX VERSION 1.00)

set(CMAKE_VERBOSE_MAKEFILE ON CACHE BOOL "Enable verbose output from the build system")
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # Creates compile_commands.json file for easier debugging and IDE support

set(SBLPC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../vendor/CMSIS_CORE_LPC11xx" CACHE PATH "Path to the 'CMSIS_CORE_LPC11xx' directory")
set(SBLIB_PATH "${CMAKE_SOURCE_DIR}/../../sblib" CACHE PATH "Path to the sblib project")

# Toolchain file is set in CMakePresets.json or on command line
if(CMAKE_CROSSCOMPILING AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    message(FATAL_ERROR "Cross-compiling but CMAKE_TOOLCHAIN_FILE not set. Set in CMakePresets.json or configure with -DCMAKE_TOOLCHAIN_FILE=<path to>/arm-none-eabi_mcuxpresso.cmake")
endif()
if(CMAKE_CROSSCOMPILING AND DEFINED CMAKE_TOOLCHAIN_FILE AND NOT EXISTS "${CMAKE_TOOLCHAIN_FILE}")
    message(FATAL_ERROR "Toolchain file does not exist: ${CMAKE_TOOLCHAIN_FILE}")
endif()
if (NOT EXISTS "${SBLPC_DIR}")
    message(FATAL_ERROR "CMSIS_CORE_LPC11xx project not found. Check setting of SBLPC_DIR (${SBLPC_DIR})")
endif()
if (NOT EXISTS "${SBLIB_PATH}")
    message(FATAL_ERROR "sblib project not found. Check setting of SBLIB_PATH (${SBLIB_PATH})")
endif()


# include source code
include(example-serial-soft_uart.cmake)

set(TARGET_ARM ${PROJECT_NAME}_arm)

add_executable(${TARGET_ARM} ${SB_EXAMPLE_SERIAL_SOFT_UART_SRC})

target_include_directories(${TARGET_ARM} PUBLIC 
    ${SBLPC_DIR}/inc
    ${SBLIB_PATH}/inc
#    ${CMAKE_CURRENT_SOURCE_DIR}/inc
)

add_subdirectory(${SBLIB_PATH} sblib)
add_subdirectory(${SBLPC_DIR} CMSIS_CORE_LPC11xx)
target_link_libraries(${TARGET_ARM} PUBLIC sblib_arm CMSIS_CORE_LPC11xx_arm)
add_compile_definitions(
    __LPC11XX__
    $<$<CONFIG:Release>:NDEBUG>
    $<$<CONFIG:Debug>:DEBUG>
)

if(CMAKE_CROSSCOMPILING)
    message(NOTICE "Configuring ${PROJECT_NAME} for ARM architecture.")
    # Keep the handlers global with LTO, otherwise __valid_user_code_checksum (LPC boot ROM "valid user code"
    # check) in the linker script is calculated from the wrong addresses.
    target_link_options(${TARGET_ARM} PRIVATE -Wl,--undefined=NMI_Handler -Wl,--undefined=HardFault_Handler)
    set(linkerScript ${CMAKE_CURRENT_SOURCE_DIR}/linkscripts/example-serial-soft_uart_Debug_complete.ld)
    target_link_options(${TARGET_ARM} PRIVATE -T ${linkerScript})
    # Relink when the linker script changes, the build system does not track files passed with -T
    set_target_properties(${TARGET_ARM} PROPERTIES LINK_DEPENDS ${linkerScript})
    target_link_options(${TARGET_ARM} PRIVATE -Xlinker -Map=$<TARGET_FILE_DIR:${TARGET_ARM}>/${TARGET_ARM}.map)

    add_custom_command(TARGET ${TARGET_ARM} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${TARGET_ARM}> $<TARGET_FILE_DIR:${TARGET_ARM}>/${TARGET_ARM}.hex
    )
    add_custom_command(TARGET ${TARGET_ARM} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${TARGET_ARM}> $<TARGET_FILE_DIR:${TARGET_ARM}>/${TARGET_ARM}.bin
    )
    # Stop if the vector table checksum is wrong or the word at 0x2FC is a code read protection value;
    # the image starts at 0x0 (flash origin in linkerScript)
    add_custom_command(TARGET ${TARGET_ARM} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -DIMAGE=$<TARGET_FILE_DIR:${TARGET_ARM}>/${TARGET_ARM}.bin
                -P ${SBLIB_PATH}/../firmware_updater/bootloader/check_lpc_image.cmake
        VERBATIM
    )
else()
    message(FATAL_ERROR "Unknown architecture. (project ${PROJECT_NAME})")
endif()