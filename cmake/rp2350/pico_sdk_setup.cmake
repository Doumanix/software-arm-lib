# Pico SDK setup for RP2350 builds (SBLIB_MCU=RP2350).
#
# Must be included BEFORE project() of the top-level CMake project, e.g.
#
#   cmake_minimum_required(VERSION 3.28)
#   include(<sblib repo>/cmake/rp2350/pico_sdk_setup.cmake)
#   project(my_app C CXX ASM)
#   pico_sdk_init()
#
# Defaults (all can be overridden on the command line / in presets):
#   PICO_SDK_PATH       CMake variable, then environment; optional fetch of release 2.2.0
#   PICO_PLATFORM       rp2350-arm-s (Cortex-M33, secure)
#   SBLIB_BOARD         pico2_testboard (sblib pin mapping; custom + SBLIB_BOARD_HEADER for own boards)
#   PICO_BOARD          pico2 for SBLIB_BOARD=pico2_testboard (Pico SDK board: flash size, clocks)
#   PICO_TOOLCHAIN_PATH environment ARM_TOOLCHAIN_PATH or MCUXPRESSO_TOOLCHAIN_PATH,
#                       so LPC1115 and RP2350 are built with the same arm-none-eabi GCC
#   picotool_DIR        environment PICOTOOL_DIR (picotool 2.2.0; the Pico SDK 2.2.0 accepts 2.1.1 or newer)
#   PICO_LINKER_SCRIPT_PATH  sblib/linker/rp2350 (SDK memory map with the bus interrupt path in RAM)

if(DEFINED PROJECT_NAME)
    message(FATAL_ERROR "pico_sdk_setup.cmake must be included before project()")
endif()

# sblib board: pin mapping of the controller board (sblib/inc/sblib/io_pin_names.h).
#   pico2_testboard  Raspberry Pi Pico 2 with KNX bus coupler (Pico SDK board pico2)
#   custom           own board header, file name in SBLIB_BOARD_HEADER
set(SBLIB_BOARD "pico2_testboard" CACHE STRING "sblib board (pico2_testboard, custom)")
set_property(CACHE SBLIB_BOARD PROPERTY STRINGS pico2_testboard custom)
set(SBLIB_BOARD_HEADER "" CACHE STRING "Board header file for SBLIB_BOARD=custom")

set(PICO_PLATFORM "rp2350-arm-s" CACHE STRING "Pico SDK platform")
if(SBLIB_BOARD STREQUAL "pico2_testboard")
    set(PICO_BOARD "pico2" CACHE STRING "Pico SDK board")
    if(NOT PICO_BOARD STREQUAL "pico2")
        message(WARNING "SBLIB_BOARD=pico2_testboard expects PICO_BOARD=pico2, but PICO_BOARD is ${PICO_BOARD}")
    endif()
endif()

if(NOT PICO_TOOLCHAIN_PATH)
    if(DEFINED ENV{ARM_TOOLCHAIN_PATH} AND NOT "$ENV{ARM_TOOLCHAIN_PATH}" STREQUAL "")
        set(PICO_TOOLCHAIN_PATH "$ENV{ARM_TOOLCHAIN_PATH}" CACHE PATH "arm-none-eabi toolchain directory")
    elseif(DEFINED ENV{MCUXPRESSO_TOOLCHAIN_PATH} AND NOT "$ENV{MCUXPRESSO_TOOLCHAIN_PATH}" STREQUAL "")
        set(PICO_TOOLCHAIN_PATH "$ENV{MCUXPRESSO_TOOLCHAIN_PATH}" CACHE PATH "arm-none-eabi toolchain directory")
    endif()
endif()

# picotool (host tool, needed by the Pico SDK for RP2350 builds). Without it the SDK
# tries to download and build picotool from source, which needs a host C/C++ compiler.
# Point the environment variable PICOTOOL_DIR to a directory containing picotoolConfig.cmake.
if(NOT picotool_DIR AND DEFINED ENV{PICOTOOL_DIR} AND NOT "$ENV{PICOTOOL_DIR}" STREQUAL "")
    set(picotool_DIR "$ENV{PICOTOOL_DIR}" CACHE PATH "Directory containing picotoolConfig.cmake")
endif()

# Memory map: the Pico SDK memory map with the functions of the bus, timer and PIO interrupts
# in RAM (sblib/linker/rp2350/memmap_default.ld). Only the default binary type is provided;
# set PICO_LINKER_SCRIPT_PATH to the SDK directory for the plain SDK memory maps.
if(NOT PICO_LINKER_SCRIPT_PATH)
    get_filename_component(PICO_LINKER_SCRIPT_PATH "${CMAKE_CURRENT_LIST_DIR}/../../sblib/linker/rp2350" ABSOLUTE)
endif()

# Check after linking that the interrupt path runs from RAM (sblib_ram_check.cmake): at the end of the configuration
# every executable target of the top-level directory linked with this memory map gets a POST_BUILD step. It fails if
# a function reached directly from the bus, timer or PIO interrupt lies in flash. The image itself is not changed.
function(sblib_rp2350_add_ram_checks)
    get_filename_component(_ours "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../sblib/linker/rp2350" ABSOLUTE)
    get_filename_component(_used "${PICO_LINKER_SCRIPT_PATH}" ABSOLUTE)
    if(NOT _used STREQUAL _ours)
        message(STATUS "RP2350 RAM check skipped: PICO_LINKER_SCRIPT_PATH is ${_used}, "
                "not the sblib memory map ${_ours}")
        return()
    endif()
    # Default binary type as in pico_standard_link of the SDK (its variable is not visible in this directory)
    if(PICO_DEFAULT_BINARY_TYPE)
        if(NOT PICO_DEFAULT_BINARY_TYPE STREQUAL "default")
            return()
        endif()
    elseif(PICO_NO_FLASH OR PICO_USE_BLOCKED_RAM OR PICO_COPY_TO_RAM)
        return()
    endif()
    get_filename_component(_sdk "${PICO_SDK_PATH}" ABSOLUTE)
    get_filename_component(_toolchain_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    find_program(SBLIB_CXXFILT NAMES arm-none-eabi-c++filt HINTS "${_toolchain_bin}" NO_DEFAULT_PATH)
    set(_cxxfilt "")
    if(SBLIB_CXXFILT)
        set(_cxxfilt "${SBLIB_CXXFILT}")
    endif()
    set(_dirs "${CMAKE_SOURCE_DIR}")
    while(_dirs)
        list(POP_FRONT _dirs _dir)
        get_property(_subdirs DIRECTORY "${_dir}" PROPERTY SUBDIRECTORIES)
        list(APPEND _dirs ${_subdirs})
        get_property(_targets DIRECTORY "${_dir}" PROPERTY BUILDSYSTEM_TARGETS)
        foreach(_target IN LISTS _targets)
            get_target_property(_type ${_target} TYPE)
            get_target_property(_script ${_target} PICO_TARGET_LINKER_SCRIPT)
            get_target_property(_binary_type ${_target} PICO_TARGET_BINARY_TYPE)
            cmake_path(IS_PREFIX _sdk "${_dir}" _in_sdk)
            if(NOT _type STREQUAL "EXECUTABLE" OR _in_sdk OR _script)
                continue()
            endif()
            if(_binary_type AND NOT _binary_type STREQUAL "default")
                continue()
            endif()
            # A POST_BUILD step is only possible in the directory of the target, the deferred call runs at the top
            if(NOT _dir STREQUAL CMAKE_SOURCE_DIR)
                message(WARNING "RP2350 RAM check: ${_target} is defined in ${_dir}, not in the top-level directory, "
                        "and is not checked.")
                continue()
            endif()
            add_custom_command(TARGET ${_target} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" "-DELF=$<TARGET_FILE:${_target}>" "-DOBJDUMP=${CMAKE_OBJDUMP}"
                        "-DADDR2LINE=${CMAKE_ADDR2LINE}" "-DCXXFILT=${_cxxfilt}"
                        -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/sblib_ram_check.cmake"
                VERBATIM)
        endforeach()
    endwhile()
endfunction()
cmake_language(DEFER CALL sblib_rp2350_add_ram_checks)

include("${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake")
