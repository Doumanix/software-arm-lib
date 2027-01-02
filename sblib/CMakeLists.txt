cmake_minimum_required(VERSION 3.28)

# Target MCU. LPC1115 is the default and behaves exactly as before.
set(SBLIB_MCU "LPC1115" CACHE STRING "Target microcontroller (LPC1115, RP2350)")
set_property(CACHE SBLIB_MCU PROPERTY STRINGS LPC1115 RP2350)
if(NOT SBLIB_MCU MATCHES "^(LPC1115|RP2350)$")
    message(FATAL_ERROR "Unknown SBLIB_MCU '${SBLIB_MCU}'. Valid values: LPC1115, RP2350")
endif()

# RP2350: the Pico SDK must be imported before the first project() call.
# If sblib is built as part of an application, the application does this
# (include cmake/rp2350/pico_sdk_setup.cmake before its project()).
if(SBLIB_MCU STREQUAL "RP2350" AND NOT DEFINED PROJECT_NAME)
    include(${CMAKE_CURRENT_LIST_DIR}/../cmake/rp2350/pico_sdk_setup.cmake)
endif()

project(sblib LANGUAGES CXX VERSION 2.10)

# Maximum APDU length of a received telegram (number of octets after the TPCI octet, KNX 3/2/2 2.2.5).
# 15 is the default and accepts standard frames only. 16..254 also accepts L_Data_Extended frames;
# the telegram buffers then grow to 9 + SBLIB_MAX_APDU_LENGTH bytes.
set(SBLIB_MAX_APDU_LENGTH 15 CACHE STRING "Maximum APDU length of a received telegram (15..254, 15: standard frames only)")
if(NOT SBLIB_MAX_APDU_LENGTH MATCHES "^[0-9]+$" OR SBLIB_MAX_APDU_LENGTH LESS 15 OR SBLIB_MAX_APDU_LENGTH GREATER 254)
    message(FATAL_ERROR "SBLIB_MAX_APDU_LENGTH (${SBLIB_MAX_APDU_LENGTH}) must be a number from 15 to 254")
endif()

# Result of the last sending process and "bus at rest" for the application (Bus::sendStatus(), Bus::idle()).
# OFF is the default: the library is built as before.
option(SBLIB_BUS_SEND_RESULT "Enable Bus::sendStatus() and Bus::idle() for the application." OFF)

# Second entry for sending a frame, Bus::sendTelegramKeepSource(): the sender address of the frame stays as the
# caller wrote it.
# OFF is the default: the library is built as before.
option(SBLIB_BUS_SEND_KEEP_SOURCE "Enable Bus::sendTelegramKeepSource() for the application." OFF)

# Number of additional physical addresses that the bus acknowledges like the own address, Bus::setExtraAddress().
# 0 is the default: the library is built as before.
set(SBLIB_BUS_EXTRA_ADDRESSES 0 CACHE STRING "Number of additional physical addresses of the bus (0..255, 0: none)")
if(NOT SBLIB_BUS_EXTRA_ADDRESSES MATCHES "^[0-9]+$" OR SBLIB_BUS_EXTRA_ADDRESSES GREATER 255)
    message(FATAL_ERROR "SBLIB_BUS_EXTRA_ADDRESSES (${SBLIB_BUS_EXTRA_ADDRESSES}) must be a number from 0 to 255")
endif()

# Size of the user EEPROM of System B in octets (UserEepromSYSTEMB::USER_EEPROM_SIZE): the RAM mirror and one copy of
# it in the flash. The data relative allocation hands out the range from 0x3700 up to the last octet in front of the end.
# 3072 is the default: the library is built as before. Allowed are 3072, 3584 and 4096 only: UserEeprom::writeMirror()
# writes the copy in pieces of 1024 octets and the last piece must be a size that the programming of the flash accepts
# (256, 512, 1024 or 4096 octets on the host emulation of the tests, a multiple of 256 on the RP2350). A copy must also
# fit into a flash sector (UserEepromSYSTEMB::USER_EEPROM_FLASH_SIZE).
set(SBLIB_SYSTEMB_USER_EEPROM_SIZE 3072 CACHE STRING
    "Size of the System B user EEPROM in octets (3072, 3584 or 4096, 3072: default)")
if(NOT SBLIB_SYSTEMB_USER_EEPROM_SIZE MATCHES "^(3072|3584|4096)$")
    message(FATAL_ERROR
        "SBLIB_SYSTEMB_USER_EEPROM_SIZE (${SBLIB_SYSTEMB_USER_EEPROM_SIZE}) must be 3072, 3584 or 4096: the copy in the "
        "flash is written in pieces of 1024 octets and the last piece must be a size that the flash accepts")
endif()

# Write guard of the System B core: before a service writes, the core asks the device, SystemBHost::writeAllowed(),
# e.g. for a write protection that the programming button releases. OFF is the default: the library is built as before.
option(SBLIB_SYSTEMB_WRITE_GUARD "Ask SystemBHost::writeAllowed() before a service of the System B core writes." OFF)

# Coupler specific services of the System B core for a KNXnet/IP router: A_FilterTable_Open, _Read and _Write on the
# filter table of the device, SystemBHost::readFilterTable() and writeFilterTable(), A_NetworkParameter_Read of the
# router object and SystemBHost::resetToDefault() after a Master Reset. OFF is the default: the library is built as
# before.
option(SBLIB_SYSTEMB_COUPLER_SERVICES "Serve the coupler specific services in the System B core." OFF)

# Extended services of the System B core: A_PropertyExtValue_Read, _WriteCon, _WriteUnCon, _InfoReport,
# A_PropertyExtDescription_Read, A_FunctionPropertyExtCommand, A_FunctionPropertyExtState_Read, A_FunctionPropertyCommand,
# A_FunctionPropertyState_Read (KNX 03_03_07 3.4.3.2, 3.4.5, 3.4.7, 3.4.8) and A_MemoryExtended_Read and _Write (3.4.9),
# see systemb_services_extended.cpp and systemb_services_extended_memory.cpp. A KNXnet/IP router needs them for its
# function property. OFF is the default: the library is built as before.
option(SBLIB_SYSTEMB_EXTENDED_SERVICES "Serve the extended services in the System B core." OFF)
if(SBLIB_SYSTEMB_EXTENDED_SERVICES AND SBLIB_MAX_APDU_LENGTH LESS 16)
    message(FATAL_ERROR "SBLIB_SYSTEMB_EXTENDED_SERVICES needs SBLIB_MAX_APDU_LENGTH 16 or more (found ${SBLIB_MAX_APDU_LENGTH}): "
            "the A_PropertyExtDescription_Response has 16 octets behind the TPCI octet, more than a standard frame holds")
endif()

# Bus monitor hook: every frame on the bus (also faulty ones and acknowledges) with its status and the time of its start
# bit, Bus::monitorMode(), Bus::monitorRead(). RP2350 only (the time comes from its edge capture).
# OFF is the default: the library is built as before. The ring holds SBLIB_BUS_MONITOR_DEPTH entries (a power of 2).
option(SBLIB_BUS_MONITOR "Enable the bus monitor hook of Bus (RP2350 only)." OFF)
set(SBLIB_BUS_MONITOR_DEPTH 16 CACHE STRING "Number of frames of the bus monitor ring (power of 2, 1..256)")
if(SBLIB_BUS_MONITOR AND NOT SBLIB_BUS_MONITOR_DEPTH MATCHES "^(1|2|4|8|16|32|64|128|256)$")
    message(FATAL_ERROR "SBLIB_BUS_MONITOR_DEPTH (${SBLIB_BUS_MONITOR_DEPTH}) must be a power of 2 from 1 to 256")
endif()

# Acknowledge filter hook: the bus asks a function of the application whether a frame that it does not take itself
# is acknowledged (no acknowledge, ACK, NACK or BUSY), Bus::setAckFilter(). A frame with ACK is taken as one to the
# own address. Needed by a coupler, which acknowledges the frames that it routes (KNX 03_03_03 2.4.2.4.4).
# OFF is the default: the library is built as before.
option(SBLIB_BUS_ACK_FILTER "Enable the acknowledge filter hook of Bus for couplers." OFF)
# With the hook the bus takes received frames into a queue instead of the single buffer Bus::telegram, so that a coupler
# takes the next frame before the main program has handled the last one. Bus::telegram is the oldest frame of it.
set(SBLIB_BUS_RX_QUEUE_SIZE 4 CACHE STRING "Number of places of the receive queue with SBLIB_BUS_ACK_FILTER (2..64)")
if(SBLIB_BUS_ACK_FILTER AND (NOT SBLIB_BUS_RX_QUEUE_SIZE MATCHES "^[0-9]+$" OR SBLIB_BUS_RX_QUEUE_SIZE LESS 2 OR
                             SBLIB_BUS_RX_QUEUE_SIZE GREATER 64))
    message(FATAL_ERROR "SBLIB_BUS_RX_QUEUE_SIZE (${SBLIB_BUS_RX_QUEUE_SIZE}) must be a number from 2 to 64")
endif()

# Number of KNX buses of the device, each on a line of its own: a coupler has two or three. Bus 0 is the bus of the BCU
# (timer16_1, PIN_EIB_RX, PIN_EIB_TX); the application creates the further ones with the timer, the pins and the PIO
# block of their line (sblib/extra_bus.h). For the RP2350 (sblib_rp2350) and the host tests (sblib_x64) only, the
# LPC1115 has one bus. 3 at most: the timer of each bus needs one of the three free alarms of TIMER0 of the RP2350.
# 1 is the default: the library is built as before.
set(SBLIB_BUS_COUNT 1 CACHE STRING "Number of KNX buses of the device (1..3, RP2350 and x64 only, 1: one bus)")
if(NOT SBLIB_BUS_COUNT MATCHES "^[1-3]$")
    message(FATAL_ERROR "SBLIB_BUS_COUNT (${SBLIB_BUS_COUNT}) must be a number from 1 to 3")
endif()

if(SBLIB_MCU STREQUAL "RP2350")
    enable_language(C ASM)
    if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
        pico_sdk_init()
    elseif(NOT COMMAND pico_sdk_init)
        message(FATAL_ERROR "SBLIB_MCU=RP2350: include cmake/rp2350/pico_sdk_setup.cmake before project() of the application")
    endif()
    # Board (pin mapping, see inc/sblib/io_pin_names.h). The default is set in pico_sdk_setup.cmake.
    if(SBLIB_BOARD STREQUAL "pico2_testboard")
        set(SBLIB_BOARD_DEFINITION SBLIB_BOARD_RP2350_PICO2_TESTBOARD)
    elseif(SBLIB_BOARD STREQUAL "custom")
        if(NOT SBLIB_BOARD_HEADER)
            message(FATAL_ERROR "SBLIB_BOARD=custom requires SBLIB_BOARD_HEADER (board header file name, found via the include path)")
        endif()
        set(SBLIB_BOARD_DEFINITION "SBLIB_BOARD_HEADER=\"${SBLIB_BOARD_HEADER}\"")
    else()
        message(FATAL_ERROR "Unknown SBLIB_BOARD '${SBLIB_BOARD}'. Valid values: pico2_testboard, custom")
    endif()
    message(NOTICE "Configuring ${PROJECT_NAME} for RP2350 (SBLIB_BOARD=${SBLIB_BOARD}, PICO_PLATFORM=${PICO_PLATFORM}, PICO_BOARD=${PICO_BOARD}).")
    # The RP2350 platform sources of the sblib, see SBLIB_RP2350_SRC in sblib.cmake.
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    include(sblib.cmake)
    add_library(sblib_rp2350 STATIC ${SBLIB_RP2350_SRC})
    # The further buses of the device (SBLIB_BUS_COUNT greater than 1): not built with one bus
    if(NOT SBLIB_BUS_COUNT EQUAL 1)
        target_sources(sblib_rp2350 PRIVATE inc/sblib/extra_bus.h src/rp2350/bus_extra.cpp)
    endif()
    # One section per function and object, so that --gc-sections of the SDK link drops the unused parts of each
    # object (pico_standard_link sets the flags only for the program itself). The memory map copies the code of the
    # interrupt path to RAM per object, unused functions there cost RAM. PICO_NO_GC_SECTIONS turns off the flags and
    # --gc-sections in the SDK, here as well: without --gc-sections the extra sections drop nothing.
    if(NOT PICO_NO_GC_SECTIONS)
        target_compile_options(sblib_rp2350 PRIVATE -ffunction-sections -fdata-sections)
    endif()
    target_include_directories(sblib_rp2350 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/inc)
    target_compile_definitions(sblib_rp2350 PUBLIC
        ${SBLIB_BOARD_DEFINITION}
        $<$<CONFIG:Release>:NDEBUG>
        $<$<CONFIG:Debug>:DEBUG>
        SBLIB_MAX_APDU_LENGTH=${SBLIB_MAX_APDU_LENGTH}
        $<$<BOOL:${SBLIB_BUS_SEND_RESULT}>:SBLIB_BUS_SEND_RESULT>
        $<$<BOOL:${SBLIB_BUS_SEND_KEEP_SOURCE}>:SBLIB_BUS_SEND_KEEP_SOURCE>
        $<$<NOT:$<STREQUAL:${SBLIB_BUS_EXTRA_ADDRESSES},0>>:SBLIB_BUS_EXTRA_ADDRESSES=${SBLIB_BUS_EXTRA_ADDRESSES}>
        $<$<NOT:$<STREQUAL:${SBLIB_SYSTEMB_USER_EEPROM_SIZE},3072>>:SBLIB_SYSTEMB_USER_EEPROM_SIZE=${SBLIB_SYSTEMB_USER_EEPROM_SIZE}>
        $<$<BOOL:${SBLIB_SYSTEMB_WRITE_GUARD}>:SBLIB_SYSTEMB_WRITE_GUARD>
        $<$<BOOL:${SBLIB_SYSTEMB_COUPLER_SERVICES}>:SBLIB_SYSTEMB_COUPLER_SERVICES>
        $<$<BOOL:${SBLIB_SYSTEMB_EXTENDED_SERVICES}>:SBLIB_SYSTEMB_EXTENDED_SERVICES>
        $<$<BOOL:${SBLIB_BUS_MONITOR}>:SBLIB_BUS_MONITOR>
        $<$<BOOL:${SBLIB_BUS_MONITOR}>:SBLIB_BUS_MONITOR_DEPTH=${SBLIB_BUS_MONITOR_DEPTH}>
        $<$<BOOL:${SBLIB_BUS_ACK_FILTER}>:SBLIB_BUS_ACK_FILTER>
        $<$<BOOL:${SBLIB_BUS_ACK_FILTER}>:SBLIB_BUS_RX_QUEUE_SIZE=${SBLIB_BUS_RX_QUEUE_SIZE}>
        $<$<NOT:$<STREQUAL:${SBLIB_BUS_COUNT},1>>:SBLIB_BUS_COUNT=${SBLIB_BUS_COUNT}>
    )
    target_link_libraries(sblib_rp2350 PUBLIC
        hardware_clocks
        hardware_flash
        hardware_sync
        hardware_gpio
        hardware_i2c
        hardware_irq
        hardware_timer
        hardware_watchdog
        pico_rand
        pico_unique_id
        hardware_dma
        hardware_pio
    )

    # Persistent storage at the end of the flash (UserEeprom, MemMapper), see linker/rp2350_storage.ld.
    # The last EepromStoreRegion::Rp2350Units sectors are the region of the EepromPageStore (eepromStoreRegion(),
    # includes the sector of the legacy UserEeprom). The sectors in front of them are free for a MemMapper.
    set(SBLIB_RP2350_STORAGE_SIZE 32768 CACHE STRING "Size of the persistent storage at the end of the flash in bytes (multiple of 4096)")
    math(EXPR _storage_rest "${SBLIB_RP2350_STORAGE_SIZE} % 4096")
    if(SBLIB_RP2350_STORAGE_SIZE LESS 4096 OR NOT _storage_rest EQUAL 0)
        message(FATAL_ERROR "SBLIB_RP2350_STORAGE_SIZE (${SBLIB_RP2350_STORAGE_SIZE}) must be a multiple of 4096 and at least 4096")
    endif()
    # The number of sectors of the store region has one source, EepromStoreRegion::Rp2350Units in the header.
    # A smaller storage (e.g. a stale cache entry of an earlier default) would leave the store without a region,
    # eepromStoreRegion() would report 0 units and the device would fail only at its start.
    set(_store_region_header ${CMAKE_CURRENT_SOURCE_DIR}/inc/sblib/eib/eepromStoreRegion.h)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_store_region_header})
    file(STRINGS ${_store_region_header} _store_units REGEX "Rp2350Units = [0-9]+")
    string(REGEX REPLACE ".*Rp2350Units = ([0-9]+).*" "\\1" _store_units "${_store_units}")
    if(NOT _store_units MATCHES "^[0-9]+$")
        message(FATAL_ERROR "EepromStoreRegion::Rp2350Units not found in ${_store_region_header}")
    endif()
    math(EXPR _store_region_size "${_store_units} * 4096")
    if(SBLIB_RP2350_STORAGE_SIZE LESS _store_region_size)
        message(FATAL_ERROR "SBLIB_RP2350_STORAGE_SIZE (${SBLIB_RP2350_STORAGE_SIZE}) is smaller than the "
                "${_store_region_size} bytes of the EepromPageStore region (${_store_units} sectors). Stale CMake "
                "cache? Set -DSBLIB_RP2350_STORAGE_SIZE=32768 or remove the cache entry.")
    endif()
    set(_storage_ld ${CMAKE_CURRENT_SOURCE_DIR}/linker/rp2350_storage.ld)
    target_link_options(sblib_rp2350 INTERFACE
        "LINKER:--defsym=__sblib_storage_size=${SBLIB_RP2350_STORAGE_SIZE}"
        "LINKER:-T,${_storage_ld}"
    )
    set_property(TARGET sblib_rp2350 APPEND PROPERTY INTERFACE_LINK_DEPENDS ${_storage_ld})
    return()
endif()

set(CMAKE_VERBOSE_MAKEFILE ON CACHE BOOL "Enable verbose output from the build system")
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # Creates compile_commands.json file for easier debugging and IDE support

set(SBLPC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../vendor/CMSIS_CORE_LPC11xx CACHE PATH "Path to the 'CMSIS_CORE_LPC11xx' directory")
set(SBLIB_CPU_EMULATION_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../test/sblib/cpu-emu CACHE PATH "Path to the sblib 'cpu-emu' directory")
set(SBLIB_LOGGING_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../logging CACHE PATH "UNTESTED! Path to the sblib 'logging' source directory")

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
if (NOT EXISTS "${SBLIB_CPU_EMULATION_DIR}")
    message(FATAL_ERROR "cpu-emu directory not found. Check setting of SBLIB_CPU_EMULATION_DIR (${SBLIB_CPU_EMULATION_DIR})")
endif()

# Create options
set(SBLIB_ARCHITECTURE "arm" CACHE STRING "Architecture to build for (arm, x86, x64).")
set_property(CACHE SBLIB_ARCHITECTURE PROPERTY STRINGS arm x86 x64)
option(SBLIB_DEBUG_BUS "Enable dumping of state machine interrupt data e.g timer values." OFF)
option(SBLIB_DEBUG_BUS_BITLEVEL "Extension used with DEBUG_BUS to dump interrupt of each bit -
                                 Use with care due to easy overflow of the trace buffer." OFF)
option(SBLIB_INCLUDE_SERIAL "sblib should open serial port." OFF)
set(SBLIB_SERIAL_SPEED "OFF" CACHE STRING "Serial port speed for debugging (OFF, 57600, 115200, 230400, 576000, 1500000).")
set_property(CACHE SBLIB_SERIAL_SPEED PROPERTY STRINGS OFF 57600 115200 230400 576000 1500000)
option(SBLIB_DUMP_TELEGRAMS "Dump rx and tx telegrams, incl. received ack and timing info over serial interface." OFF)
set(SBLIB_PIO_FOR_TEL_END_IND "OFF" CACHE STRING "Toggles defined PIOx_y pin at the end of a received telegram.")
option(SBLIB_DUMP_COM_OBJ "Dump object handling information on app-server level over serial interface." OFF)
option(SBLIB_DUMP_MEM_OPS "Dump APCI_MEMORY_WRITE_PDU and APCI_MEMORY_READ_PDU over serial interface." OFF)
option(SBLIB_DUMP_PROPERTIES "Dump interface object and property handling over serial interface." OFF)
option(SBLIB_DUMP_TL4 "Dump transport layer 4 protocol handling over serial interface." OFF)
set(SBLIB_SERIAL_RX_PIN "OFF" CACHE STRING "Serial receive pin to use (PIOx_y).")
set(SBLIB_SERIAL_TX_PIN "OFF" CACHE STRING "Serial transmit pin to use (PIOx_y).")
option(SBLIB_ROUTER "Enable to build a ROUTER." OFF)
option(SBLIB_BUSMONITOR "Enables bus monitoring: dump of all bus traffic incl. timing info (no sending, no processing of rx-telegrams)." OFF)
option(SBLIB_LOGGING "UNTESTED! Whether to log through the serial port" OFF)

# Several buses in one device (SBLIB_BUS_COUNT above) only for the host tests here: the LPC1115 has one bus
if(NOT SBLIB_BUS_COUNT EQUAL 1 AND NOT SBLIB_ARCHITECTURE STREQUAL "x64")
    message(FATAL_ERROR "SBLIB_BUS_COUNT (${SBLIB_BUS_COUNT}) greater than 1 needs the RP2350 or the host tests (x64), "
            "the LPC1115 (SBLIB_ARCHITECTURE ${SBLIB_ARCHITECTURE}) has one bus")
endif()

# sblib source code
include(sblib.cmake) # list of all sblib source code files (*.h, *.cpp, ...)

# Targets
set(TARGET_ARM ${PROJECT_NAME}_arm)
# The same ARM sblib, but Debug with -Og: for applications whose Debug image does not fit into the flash with -O0
set(TARGET_ARM_OG ${PROJECT_NAME}_arm_og)
set(TARGET_X86 ${PROJECT_NAME}_x86)
set(TARGET_X64 ${PROJECT_NAME}_x64)
set(SBLIB_ARM_SRC ${SBLIB_SRC})
list(REMOVE_ITEM SBLIB_ARM_SRC ${SBLIB_LPC11XX_EXCLUDED_SRC})
add_library(${TARGET_ARM} STATIC ${SBLIB_ARM_SRC}) # ARM sblib
# ARM sblib, Debug with -Og, built only when linked
add_library(${TARGET_ARM_OG} STATIC EXCLUDE_FROM_ALL ${SBLIB_ARM_SRC})
add_library(${TARGET_X86} STATIC ${SBLIB_SRC}) # 32bit sblib
add_library(${TARGET_X64} STATIC ${SBLIB_SRC}) # 64bit sblib

# common includes
foreach(target ${TARGET_ARM} ${TARGET_ARM_OG} ${TARGET_X86} ${TARGET_X64})
    # sblib
    target_include_directories(${target} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/inc)
    # The telegram buffer size depends on it, so the application needs the same value
    target_compile_definitions(${target} PUBLIC SBLIB_MAX_APDU_LENGTH=${SBLIB_MAX_APDU_LENGTH})
    target_compile_definitions(${target} PUBLIC $<$<BOOL:${SBLIB_BUS_SEND_RESULT}>:SBLIB_BUS_SEND_RESULT>)
    target_compile_definitions(${target} PUBLIC $<$<BOOL:${SBLIB_BUS_SEND_KEEP_SOURCE}>:SBLIB_BUS_SEND_KEEP_SOURCE>)
    target_compile_definitions(${target} PUBLIC
        $<$<NOT:$<STREQUAL:${SBLIB_BUS_EXTRA_ADDRESSES},0>>:SBLIB_BUS_EXTRA_ADDRESSES=${SBLIB_BUS_EXTRA_ADDRESSES}>
        $<$<NOT:$<STREQUAL:${SBLIB_SYSTEMB_USER_EEPROM_SIZE},3072>>:SBLIB_SYSTEMB_USER_EEPROM_SIZE=${SBLIB_SYSTEMB_USER_EEPROM_SIZE}>
        $<$<BOOL:${SBLIB_SYSTEMB_WRITE_GUARD}>:SBLIB_SYSTEMB_WRITE_GUARD>
        $<$<BOOL:${SBLIB_SYSTEMB_COUPLER_SERVICES}>:SBLIB_SYSTEMB_COUPLER_SERVICES>
        $<$<BOOL:${SBLIB_SYSTEMB_EXTENDED_SERVICES}>:SBLIB_SYSTEMB_EXTENDED_SERVICES>)
    # The LPC targets stop with an #error in bus.h when the option is on
    target_compile_definitions(${target} PUBLIC
        $<$<BOOL:${SBLIB_BUS_MONITOR}>:SBLIB_BUS_MONITOR>
        $<$<BOOL:${SBLIB_BUS_MONITOR}>:SBLIB_BUS_MONITOR_DEPTH=${SBLIB_BUS_MONITOR_DEPTH}>)
    target_compile_definitions(${target} PUBLIC
        $<$<BOOL:${SBLIB_BUS_ACK_FILTER}>:SBLIB_BUS_ACK_FILTER>
        $<$<BOOL:${SBLIB_BUS_ACK_FILTER}>:SBLIB_BUS_RX_QUEUE_SIZE=${SBLIB_BUS_RX_QUEUE_SIZE}>)
endforeach()

# Several buses: x64 only (the check above stops the configuration for the LPC1115)
target_compile_definitions(${TARGET_X64} PUBLIC
    $<$<NOT:$<STREQUAL:${SBLIB_BUS_COUNT},1>>:SBLIB_BUS_COUNT=${SBLIB_BUS_COUNT}>)

# ARM includes
foreach(target ${TARGET_ARM} ${TARGET_ARM_OG})
    message(NOTICE "CMSIS directory ${SBLPC_DIR}")
    target_include_directories(${target} PUBLIC ${SBLPC_DIR}/inc) # CMSIS_CORE_LPC11xx/inc
endforeach()

# x86, x64 includes
foreach(target ${TARGET_X86} ${TARGET_X64})
    target_include_directories(${target} PUBLIC ${SBLIB_CPU_EMULATION_DIR}) # ../test/sblib/cpu-emu
endforeach()

# common definitions
add_compile_definitions(
    __LPC11XX__
    $<$<CONFIG:Release>:NDEBUG>
    $<$<CONFIG:Debug>:DEBUG>
    $<$<AND:$<CONFIG:Debug>,$<BOOL:${SBLIB_DEBUG_BUS}>>:DEBUG_BUS>
    $<$<AND:$<CONFIG:Debug>,$<BOOL:${SBLIB_DEBUG_BUS_BITLEVEL}>>:DEBUG_BUS_BITLEVEL>
    $<$<AND:$<CONFIG:Debug>,$<BOOL:${SBLIB_INCLUDE_SERIAL}>>:INCLUDE_SERIAL>
    $<$<AND:$<CONFIG:Debug>,$<BOOL:${SBLIB_DUMP_TELEGRAMS}>>:DUMP_TELEGRAMS>
    $<$<AND:$<CONFIG:Debug>,$<BOOL:${SBLIB_DUMP_COM_OBJ}>>:DUMP_COM_OBJ>
    $<$<AND:$<CONFIG:Debug>,$<BOOL:${SBLIB_DUMP_MEM_OPS}>>:DUMP_MEM_OPS>
    $<$<AND:$<CONFIG:Debug>,$<BOOL:${SBLIB_DUMP_PROPERTIES}>>:DUMP_PROPERTIES>
    $<$<AND:$<CONFIG:Debug>,$<BOOL:${SBLIB_DUMP_TL4}>>:DUMP_TL4>
    $<$<AND:$<CONFIG:Debug>,$<BOOL:${SBLIB_ROUTER}>>:ROUTER>
    $<$<AND:$<CONFIG:Debug>,$<BOOL:${SBLIB_BUSMONITOR}>>:BUSMONITOR>
)

# Conditionally add common compile definitions which have values e.g., SERIAL_SPEED=115200
if(DEFINED SBLIB_PIO_FOR_TEL_END_IND AND NOT SBLIB_PIO_FOR_TEL_END_IND STREQUAL "" AND NOT SBLIB_PIO_FOR_TEL_END_IND STREQUAL "OFF")
    add_compile_definitions($<$<CONFIG:Debug>:PIO_FOR_TEL_END_IND=${SBLIB_PIO_FOR_TEL_END_IND}>)
endif()
if(DEFINED SBLIB_SERIAL_SPEED AND NOT SBLIB_SERIAL_SPEED STREQUAL "" AND NOT SBLIB_SERIAL_SPEED STREQUAL "OFF")
    add_compile_definitions($<$<CONFIG:Debug>:SERIAL_SPEED=${SBLIB_SERIAL_SPEED}>)
endif()
if(DEFINED SBLIB_SERIAL_RX_PIN AND NOT SBLIB_SERIAL_RX_PIN STREQUAL "" AND NOT SBLIB_SERIAL_RX_PIN STREQUAL "OFF")
    add_compile_definitions($<$<CONFIG:Debug>:SERIAL_RX_PIN=${SBLIB_SERIAL_RX_PIN}>)
endif()
if(DEFINED SBLIB_SERIAL_TX_PIN AND NOT SBLIB_SERIAL_TX_PIN STREQUAL "" AND NOT SBLIB_SERIAL_TX_PIN STREQUAL "OFF")
    add_compile_definitions($<$<CONFIG:Debug>:SERIAL_TX_PIN=${SBLIB_SERIAL_TX_PIN}>)
endif()
if(DEFINED SBLIB_LOGGING AND NOT SBLIB_LOGGING STREQUAL "" AND NOT SBLIB_LOGGING STREQUAL "OFF")
    if (NOT EXISTS "${SBLIB_LOGGING_DIR}")
        message(FATAL_ERROR "logging directory not found. Check setting of SBLIB_LOGGING_DIR (${SBLIB_LOGGING_DIR})")
    endif()
    set(SBLIB_INCLUDE_LOGGING ON)
endif()

# ARM specific compile definitions
foreach(target ${TARGET_ARM} ${TARGET_ARM_OG})
    target_compile_definitions(${target} PUBLIC
        __USE_CMSIS=CMSIS_CORE_LPC11xx
        __NEWLIB__
        CORE_M0
    )
endforeach()

# x86, x64 specific compile definitions
foreach(target ${TARGET_X86} ${TARGET_X64})
    target_compile_definitions(${target} PUBLIC IAP_EMULATION)
endforeach()

# x86, x64 specific compile options
foreach(target ${TARGET_X86} ${TARGET_X64})
    target_compile_options(${target} PRIVATE
        -Wall -Wlogical-op -Woverloaded-virtual -Wextra -pedantic
        # TODO warnings to enable in future
        # -Wconversion
        -fmessage-length=0
        -g3
        $<$<CONFIG:Debug>: -O0>
        $<$<CONFIG:Release>: -Os>
    )
endforeach()

# ARM specific compile options
# TARGET_ARM: Debug with -O0 of CMAKE_CXX_FLAGS_DEBUG. TARGET_ARM_OG differs only by -Og in Debug, for applications
# whose Debug image does not fit into the flash otherwise; it follows -O0, the last option wins. Release is the same.
target_compile_options(${TARGET_ARM_OG} PRIVATE $<$<CONFIG:Debug>:-Og>)

# Logging source
if(DEFINED SBLIB_INCLUDE_LOGGING)
    # todo This is untested
    message(NOTICE "Logging source directory: ${SBLIB_LOGGING_DIR}")
    include(${SBLIB_LOGGING_DIR}/logging.cmake)
    foreach(target ${TARGET_ARM} ${TARGET_ARM_OG} ${TARGET_X86} ${TARGET_X64})
        foreach(srcFileName ${SBLIB_LOGGING_SRC})
            target_sources(${target} PUBLIC "${SBLIB_LOGGING_DIR}/${srcFileName}")
        endforeach()
        target_include_directories(${target} PUBLIC ${SBLIB_LOGGING_DIR}/inc)
    endforeach()
endif()

# Check if cross-compiling for ARM target
if(CMAKE_CROSSCOMPILING)
    message(NOTICE "Configuring ${PROJECT_NAME} for ARM architecture.")
# Check if building for 32bit architecture
elseif(SBLIB_ARCHITECTURE STREQUAL "x86")
    message(NOTICE "Configuring ${PROJECT_NAME} for x86 architecture.")
    target_compile_options(${TARGET_X86} PRIVATE -m32)
# Check if building for 64bit architecture
elseif(SBLIB_ARCHITECTURE STREQUAL "x64")
    message(NOTICE "Configuring ${PROJECT_NAME} for x64 architecture.")
    target_compile_options(${TARGET_X64} PRIVATE -m64)
else()
    message(FATAL_ERROR "Unknown architecture ${SBLIB_ARCHITECTURE}. (project ${PROJECT_NAME})")
endif()