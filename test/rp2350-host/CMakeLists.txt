cmake_minimum_required(VERSION 3.28)

# Host unit tests of the RP2350 port. The RP2350 sources of the sblib are compiled
# for the host against a simulation of the Pico SDK functions they use (sim/pico_sim.*).
# Usage: cmake --workflow --preset host-test

project(rp2350-host-tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CATCH_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../Catch" CACHE PATH "Path to the Catch project")
set(SBLIB_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../sblib" CACHE PATH "Path to the sblib project")
# Original PIO instruction encoders of the Pico SDK (hardware/pio_instructions.h); the rest of hardware/pio.h is simulated
set(SBLIB_PICO_SDK_HEADERS_ONLY ON)
include("${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/rp2350/pico_sdk_import.cmake")
unset(SBLIB_PICO_SDK_HEADERS_ONLY)
set(PICO_SDK_PIO_INCLUDE "${PICO_SDK_PATH}/src/rp2_common/hardware_pio/include"
    CACHE PATH "Path to the include directory of hardware_pio of the Pico SDK")

enable_testing()

add_executable(rp2350_host_tests
    src/main.cpp
    src/test_timer.cpp
    src/test_timer_pio.cpp
    src/test_pico_sim.cpp
    src/timer_test_support.cpp
    sim/pico_sim.cpp
    ${SBLIB_PATH}/src/rp2350/timer.cpp
    ${SBLIB_PATH}/src/rp2350/timer_pio_rx.cpp
    ${SBLIB_PATH}/src/rp2350/timer_pio_tx.cpp
)
target_include_directories(rp2350_host_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/sim  # hardware/*.h of the Pico SDK (simulation)
    ${SBLIB_PATH}/inc
    ${SBLIB_PATH}/src                # rp2350/timer_emulation.h, the internal header of the timer emulation
    ${PICO_SDK_PIO_INCLUDE}
    ${CATCH_PATH}/inc
)
target_compile_definitions(rp2350_host_tests PRIVATE
    # Platform RP2350 without the __arm__ check of sblib/platform_detect.h
    SBLIB_PLATFORM_DETECT_H_
    SBLIB_PLATFORM_RP2350=1
    SBLIB_BOARD_RP2350_PICO2_TESTBOARD
)
target_compile_options(rp2350_host_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)

add_test(NAME rp2350_host_tests COMMAND rp2350_host_tests)

# KNX bus: the library code of src/eib/bus.cpp on top of the timer emulation and a simulated bus line
add_executable(rp2350_bus_tests
    src/main.cpp
    src/test_bus.cpp
    src/test_bus_collision.cpp
    src/test_bus_receive.cpp
    src/test_bus_repetition.cpp
    src/test_bus_lf.cpp
    src/bus_test_support.cpp
    src/timer_test_support.cpp
    sim/pico_sim.cpp
    ${SBLIB_PATH}/src/rp2350/timer.cpp
    ${SBLIB_PATH}/src/rp2350/timer_pio_rx.cpp
    ${SBLIB_PATH}/src/rp2350/timer_pio_tx.cpp
    ${SBLIB_PATH}/src/eib/bus.cpp
    ${SBLIB_PATH}/src/eib/knx_lpdu.cpp
    ${SBLIB_PATH}/src/eib/addr_tables.cpp
)
target_include_directories(rp2350_bus_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/sim
    ${SBLIB_PATH}/inc
    ${SBLIB_PATH}/src
    ${PICO_SDK_PIO_INCLUDE}
    ${CATCH_PATH}/inc
)
target_compile_definitions(rp2350_bus_tests PRIVATE
    SBLIB_PLATFORM_DETECT_H_
    SBLIB_PLATFORM_RP2350=1
    SBLIB_BOARD_RP2350_PICO2_TESTBOARD
)
target_compile_options(rp2350_bus_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)

add_test(NAME rp2350_bus_tests COMMAND rp2350_bus_tests)

# The bus tests with L_Data_Extended frames (CMake option SBLIB_MAX_APDU_LENGTH of the sblib):
# 254 with all bus tests, 56 for a frame above the buffer size
foreach(length 254 56)
    get_target_property(_sources rp2350_bus_tests SOURCES)
    get_target_property(_includes rp2350_bus_tests INCLUDE_DIRECTORIES)
    get_target_property(_definitions rp2350_bus_tests COMPILE_DEFINITIONS)
    if(length EQUAL 56)
        list(REMOVE_ITEM _sources src/test_bus_collision.cpp src/test_bus_receive.cpp src/test_bus_repetition.cpp)
    endif()
    add_executable(rp2350_bus_tests_lf${length} ${_sources})
    target_include_directories(rp2350_bus_tests_lf${length} PRIVATE ${_includes})
    target_compile_definitions(rp2350_bus_tests_lf${length} PRIVATE ${_definitions} SBLIB_MAX_APDU_LENGTH=${length})
    target_compile_options(rp2350_bus_tests_lf${length} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME rp2350_bus_tests_lf${length} COMMAND rp2350_bus_tests_lf${length})
endforeach()

# Bus::sendStatus() and Bus::idle() (CMake option SBLIB_BUS_SEND_RESULT of the sblib): the bus tests above, built with
# the option, plus the cases of src/test_bus_sendresult.cpp. The existing targets stay without the option (the library
# as it is by default), the existing cases are not changed. The variant with 56 adds the frame above the buffer size.
foreach(length 15 56)
    get_target_property(_sources rp2350_bus_tests SOURCES)
    get_target_property(_includes rp2350_bus_tests INCLUDE_DIRECTORIES)
    get_target_property(_definitions rp2350_bus_tests COMPILE_DEFINITIONS)
    if(length EQUAL 56)
        list(REMOVE_ITEM _sources src/test_bus_collision.cpp src/test_bus_receive.cpp src/test_bus_repetition.cpp)
    endif()
    add_executable(rp2350_bus_tests_sendresult${length} ${_sources} src/test_bus_sendresult.cpp)
    target_include_directories(rp2350_bus_tests_sendresult${length} PRIVATE ${_includes})
    target_compile_definitions(rp2350_bus_tests_sendresult${length} PRIVATE ${_definitions} SBLIB_BUS_SEND_RESULT
        SBLIB_MAX_APDU_LENGTH=${length})
    target_compile_options(rp2350_bus_tests_sendresult${length} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME rp2350_bus_tests_sendresult${length} COMMAND rp2350_bus_tests_sendresult${length})
endforeach()

# Bus::sendTelegramKeepSource() (CMake option SBLIB_BUS_SEND_KEEP_SOURCE of the sblib): the bus tests above, built with
# the option and with SBLIB_BUS_SEND_RESULT, plus the cases of src/test_bus_keepsource.cpp. The variant with 56 adds the
# extended frame and the frame above the buffer size; "only" is built with the option alone, without the send result.
foreach(variant 15 56 only)
    get_target_property(_sources rp2350_bus_tests SOURCES)
    get_target_property(_includes rp2350_bus_tests INCLUDE_DIRECTORIES)
    get_target_property(_definitions rp2350_bus_tests COMPILE_DEFINITIONS)
    set(_extra SBLIB_BUS_SEND_KEEP_SOURCE)
    if(variant STREQUAL "only")
        set(_length 15)
    else()
        set(_length ${variant})
        list(APPEND _extra SBLIB_BUS_SEND_RESULT)
    endif()
    if(variant EQUAL 56)
        list(REMOVE_ITEM _sources src/test_bus_collision.cpp src/test_bus_receive.cpp src/test_bus_repetition.cpp)
    endif()
    add_executable(rp2350_bus_tests_keepsource${variant} ${_sources} src/test_bus_keepsource.cpp)
    target_include_directories(rp2350_bus_tests_keepsource${variant} PRIVATE ${_includes})
    target_compile_definitions(rp2350_bus_tests_keepsource${variant} PRIVATE ${_definitions} ${_extra}
        SBLIB_MAX_APDU_LENGTH=${_length})
    target_compile_options(rp2350_bus_tests_keepsource${variant} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME rp2350_bus_tests_keepsource${variant} COMMAND rp2350_bus_tests_keepsource${variant})
endforeach()

# Additional physical addresses of the bus (CMake option SBLIB_BUS_EXTRA_ADDRESSES of the sblib, here with 3
# places): the bus tests above, built with the option, plus the cases of src/test_bus_extraaddr.cpp. The variant
# with 56 adds the extended frame.
foreach(length 15 56)
    get_target_property(_sources rp2350_bus_tests SOURCES)
    get_target_property(_includes rp2350_bus_tests INCLUDE_DIRECTORIES)
    get_target_property(_definitions rp2350_bus_tests COMPILE_DEFINITIONS)
    if(length EQUAL 56)
        list(REMOVE_ITEM _sources src/test_bus_collision.cpp src/test_bus_receive.cpp src/test_bus_repetition.cpp)
    endif()
    add_executable(rp2350_bus_tests_extraaddr${length} ${_sources} src/test_bus_extraaddr.cpp)
    target_include_directories(rp2350_bus_tests_extraaddr${length} PRIVATE ${_includes})
    target_compile_definitions(rp2350_bus_tests_extraaddr${length} PRIVATE ${_definitions}
        SBLIB_BUS_EXTRA_ADDRESSES=3 SBLIB_MAX_APDU_LENGTH=${length})
    target_compile_options(rp2350_bus_tests_extraaddr${length} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME rp2350_bus_tests_extraaddr${length} COMMAND rp2350_bus_tests_extraaddr${length})
endforeach()

# Bus monitor (CMake option SBLIB_BUS_MONITOR of the sblib, ring of 16 frames): the bus tests above, built with the
# option, plus the cases of src/test_bus_monitor.cpp. The variants 15 and 56 are built with 3 additional addresses
# (SBLIB_BUS_EXTRA_ADDRESSES), the variant 56 adds the extended frame, "only" has the monitor alone.
foreach(variant 15 56 only)
    get_target_property(_sources rp2350_bus_tests SOURCES)
    get_target_property(_includes rp2350_bus_tests INCLUDE_DIRECTORIES)
    get_target_property(_definitions rp2350_bus_tests COMPILE_DEFINITIONS)
    set(_extra SBLIB_BUS_MONITOR SBLIB_BUS_MONITOR_DEPTH=16)
    if(variant STREQUAL "only")
        set(_length 15)
    else()
        set(_length ${variant})
        list(APPEND _extra SBLIB_BUS_EXTRA_ADDRESSES=3)
    endif()
    if(variant EQUAL 56)
        list(REMOVE_ITEM _sources src/test_bus_collision.cpp src/test_bus_receive.cpp src/test_bus_repetition.cpp)
    endif()
    add_executable(rp2350_bus_tests_monitor${variant} ${_sources} src/test_bus_monitor.cpp)
    target_include_directories(rp2350_bus_tests_monitor${variant} PRIVATE ${_includes})
    target_compile_definitions(rp2350_bus_tests_monitor${variant} PRIVATE ${_definitions} ${_extra}
        SBLIB_MAX_APDU_LENGTH=${_length})
    target_compile_options(rp2350_bus_tests_monitor${variant} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME rp2350_bus_tests_monitor${variant} COMMAND rp2350_bus_tests_monitor${variant})
endforeach()

# Bus monitor with the acknowledge filter of a coupler (CMake option SBLIB_BUS_ACK_FILTER of the sblib, as the TP port
# of sbfwd uses it): the bus tests above and the cases of src/test_bus_monitor.cpp, among them those of the filter.
# Without the cases of test_bus_receive.cpp and test_bus_repetition.cpp: they expect the single receive buffer, the
# option has a receive queue instead (Bus::setAckFilter).
get_target_property(_sources rp2350_bus_tests SOURCES)
get_target_property(_includes rp2350_bus_tests INCLUDE_DIRECTORIES)
get_target_property(_definitions rp2350_bus_tests COMPILE_DEFINITIONS)
list(REMOVE_ITEM _sources src/test_bus_receive.cpp src/test_bus_repetition.cpp)
add_executable(rp2350_bus_tests_monitor_ackfilter ${_sources} src/test_bus_monitor.cpp)
target_include_directories(rp2350_bus_tests_monitor_ackfilter PRIVATE ${_includes})
target_compile_definitions(rp2350_bus_tests_monitor_ackfilter PRIVATE ${_definitions} SBLIB_BUS_MONITOR
    SBLIB_BUS_MONITOR_DEPTH=16 SBLIB_BUS_ACK_FILTER SBLIB_MAX_APDU_LENGTH=15)
target_compile_options(rp2350_bus_tests_monitor_ackfilter PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME rp2350_bus_tests_monitor_ackfilter COMMAND rp2350_bus_tests_monitor_ackfilter)

# Several buses in one device (CMake option SBLIB_BUS_COUNT of the sblib, 2 and 3): bus 0 and the further buses of
# rp2350/bus_extra.cpp, each on a line of its own (src/test_bus_extra.cpp). The existing targets stay with one bus.
foreach(count 2 3)
    add_executable(rp2350_bus_tests_count${count}
        src/main.cpp
        src/test_bus_extra.cpp
        src/bus_test_support.cpp
        src/timer_test_support.cpp
        sim/pico_sim.cpp
        ${SBLIB_PATH}/src/rp2350/timer.cpp
        ${SBLIB_PATH}/src/rp2350/timer_pio_rx.cpp
        ${SBLIB_PATH}/src/rp2350/timer_pio_tx.cpp
        ${SBLIB_PATH}/src/rp2350/bus_extra.cpp
        ${SBLIB_PATH}/src/eib/bus.cpp
        ${SBLIB_PATH}/src/eib/knx_lpdu.cpp
        ${SBLIB_PATH}/src/eib/addr_tables.cpp
    )
    get_target_property(_includes rp2350_bus_tests INCLUDE_DIRECTORIES)
    get_target_property(_definitions rp2350_bus_tests COMPILE_DEFINITIONS)
    target_include_directories(rp2350_bus_tests_count${count} PRIVATE ${_includes})
    target_compile_definitions(rp2350_bus_tests_count${count} PRIVATE ${_definitions} SBLIB_BUS_COUNT=${count})
    target_compile_options(rp2350_bus_tests_count${count} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME rp2350_bus_tests_count${count} COMMAND rp2350_bus_tests_count${count})
endforeach()
# Both further buses in PIO1 (SBLIB_BUS_COUNT 3): the shared programs there (src/test_bus_extra_shared_pio.cpp)
get_target_property(_sources rp2350_bus_tests_count3 SOURCES)
list(REMOVE_ITEM _sources src/test_bus_extra.cpp)
add_executable(rp2350_bus_tests_count3_shared_pio ${_sources} src/test_bus_extra_shared_pio.cpp)
target_include_directories(rp2350_bus_tests_count3_shared_pio PRIVATE ${_includes})
target_compile_definitions(rp2350_bus_tests_count3_shared_pio PRIVATE ${_definitions} SBLIB_BUS_COUNT=3)
target_compile_options(rp2350_bus_tests_count3_shared_pio PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME rp2350_bus_tests_count3_shared_pio COMMAND rp2350_bus_tests_count3_shared_pio)
# The cases of bus 0 (the sources of rp2350_bus_tests) with SBLIB_BUS_COUNT 2 and 3: bus 0 behaves as with one bus when
# the timer emulation takes the paths of several buses. The further buses are not begun; their handlers only have to
# exist.
get_target_property(_sources rp2350_bus_tests SOURCES)
foreach(count 2 3)
    add_executable(rp2350_bus_tests_count${count}_bus0 ${_sources} src/bus1_handler.cpp
        ${SBLIB_PATH}/src/rp2350/bus_extra.cpp)
    target_include_directories(rp2350_bus_tests_count${count}_bus0 PRIVATE ${_includes})
    target_compile_definitions(rp2350_bus_tests_count${count}_bus0 PRIVATE ${_definitions} SBLIB_BUS_COUNT=${count})
    target_compile_options(rp2350_bus_tests_count${count}_bus0 PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME rp2350_bus_tests_count${count}_bus0 COMMAND rp2350_bus_tests_count${count}_bus0)
endforeach()
# pinMode() of the TX pin of a further bus (rp2350/digital_pin.cpp with SBLIB_BUS_COUNT 2)
add_executable(rp2350_pin_tests_count2 src/main.cpp src/test_pin_extra_bus.cpp src/timer_test_support.cpp sim/pico_sim.cpp
    ${SBLIB_PATH}/src/rp2350/digital_pin.cpp
    ${SBLIB_PATH}/src/rp2350/timer.cpp
    ${SBLIB_PATH}/src/rp2350/timer_pio_rx.cpp
    ${SBLIB_PATH}/src/rp2350/timer_pio_tx.cpp
    ${SBLIB_PATH}/src/rp2350/bus_extra.cpp
)
target_include_directories(rp2350_pin_tests_count2 PRIVATE sim ${SBLIB_PATH}/inc ${SBLIB_PATH}/src ${CATCH_PATH}/inc
    ${PICO_SDK_PIO_INCLUDE})
target_compile_definitions(rp2350_pin_tests_count2 PRIVATE SBLIB_PLATFORM_DETECT_H_ SBLIB_PLATFORM_RP2350=1
    SBLIB_BOARD_RP2350_PICO2_TESTBOARD SBLIB_BUS_COUNT=2)
target_compile_options(rp2350_pin_tests_count2 PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME rp2350_pin_tests_count2 COMMAND rp2350_pin_tests_count2)
# The constructor of ExtraBusTimer (rp2350/bus_extra.cpp with SBLIB_BUS_COUNT 3): a timer or pin of another bus stops
add_executable(rp2350_extra_bus_timer_tests_count3 src/main.cpp src/test_extra_bus_timer.cpp src/bus1_handler.cpp
    src/timer_test_support.cpp sim/pico_sim.cpp
    ${SBLIB_PATH}/src/rp2350/timer.cpp
    ${SBLIB_PATH}/src/rp2350/timer_pio_rx.cpp
    ${SBLIB_PATH}/src/rp2350/timer_pio_tx.cpp
    ${SBLIB_PATH}/src/rp2350/bus_extra.cpp
)
target_include_directories(rp2350_extra_bus_timer_tests_count3 PRIVATE sim ${SBLIB_PATH}/inc ${SBLIB_PATH}/src
    ${CATCH_PATH}/inc ${PICO_SDK_PIO_INCLUDE})
target_compile_definitions(rp2350_extra_bus_timer_tests_count3 PRIVATE SBLIB_PLATFORM_DETECT_H_ SBLIB_PLATFORM_RP2350=1
    SBLIB_BOARD_RP2350_PICO2_TESTBOARD SBLIB_BUS_COUNT=3)
target_compile_options(rp2350_extra_bus_timer_tests_count3 PRIVATE -Wall -Wextra -Wno-unused-parameter)
# The case that takes the free timer of bus 2 in a process of its own, the other cases with that timer free
add_test(NAME rp2350_extra_bus_timer_tests_count3 COMMAND rp2350_extra_bus_timer_tests_count3 "~[takes]")
add_test(NAME rp2350_extra_bus_timer_tests_count3_takes COMMAND rp2350_extra_bus_timer_tests_count3 "[takes]")

# Flash (rp2350/iap.cpp) and pin (rp2350/digital_pin.cpp) modules, linked against the SDK simulation
foreach(module iap pin)
    add_executable(rp2350_${module}_tests src/main.cpp src/test_${module}.cpp sim/pico_sim.cpp)
    target_include_directories(rp2350_${module}_tests PRIVATE sim ${SBLIB_PATH}/inc ${SBLIB_PATH}/src ${CATCH_PATH}/inc
        ${PICO_SDK_PIO_INCLUDE})
    target_compile_definitions(rp2350_${module}_tests PRIVATE SBLIB_PLATFORM_DETECT_H_ SBLIB_PLATFORM_RP2350=1
        SBLIB_BOARD_RP2350_PICO2_TESTBOARD)
    target_compile_options(rp2350_${module}_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
    if(module STREQUAL "iap")
        # the flash simulation itself: src/test_flash_sim.cpp
        target_sources(rp2350_${module}_tests PRIVATE src/test_flash_sim.cpp sim/flash_sim.cpp
            ${SBLIB_PATH}/src/rp2350/iap.cpp)
        # the bootloader commands, without a Selfbus bootloader on the RP2350: src/test_bootloader_commands.cpp
        target_sources(rp2350_${module}_tests PRIVATE src/test_bootloader_commands.cpp
            ${SBLIB_PATH}/src/internal/bootloader_commands.cpp)
        target_compile_definitions(rp2350_${module}_tests PRIVATE IAP_EMULATION)
    endif()
    add_test(NAME rp2350_${module}_tests COMMAND rp2350_${module}_tests)
endforeach()
target_sources(rp2350_pin_tests PRIVATE ${SBLIB_PATH}/src/rp2350/digital_pin.cpp)

# SHT1x driver (sblib/src/i2c/SHT1x.cpp) on the RP2350 digital pins (open drain, edge pauses) against a sensor model
add_executable(rp2350_sht1x_tests
    src/main.cpp
    src/test_sht1x.cpp
    sim/pico_sim.cpp
    ${SBLIB_PATH}/src/rp2350/digital_pin.cpp
    ${SBLIB_PATH}/src/rp2350/time.cpp
    ${SBLIB_PATH}/src/digital_pin_shift.cpp
    ${SBLIB_PATH}/src/i2c/SHT1x.cpp
)
target_include_directories(rp2350_sht1x_tests PRIVATE sim ${SBLIB_PATH}/inc ${CATCH_PATH}/inc ${PICO_SDK_PIO_INCLUDE})
target_compile_definitions(rp2350_sht1x_tests PRIVATE SBLIB_PLATFORM_DETECT_H_ SBLIB_PLATFORM_RP2350=1
    SBLIB_BOARD_RP2350_PICO2_TESTBOARD)
target_compile_options(rp2350_sht1x_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME rp2350_sht1x_tests COMMAND rp2350_sht1x_tests)

# I2C master on the I2C pins of the board (sblib/src/i2c_master.cpp with rp2350/i2c_master.cpp) against a model of
# hardware_i2c of the Pico SDK (sim/hardware/i2c.h)
add_executable(rp2350_i2c_tests
    src/main.cpp
    src/test_i2c_master.cpp
    sim/pico_sim.cpp
    sim/i2c_sim.cpp
    ${SBLIB_PATH}/src/i2c_master.cpp
    ${SBLIB_PATH}/src/rp2350/i2c_master.cpp
)
target_include_directories(rp2350_i2c_tests PRIVATE sim ${SBLIB_PATH}/inc ${CATCH_PATH}/inc ${PICO_SDK_PIO_INCLUDE})
target_compile_definitions(rp2350_i2c_tests PRIVATE SBLIB_PLATFORM_DETECT_H_ SBLIB_PLATFORM_RP2350=1
    SBLIB_BOARD_RP2350_PICO2_TESTBOARD)
target_compile_options(rp2350_i2c_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME rp2350_i2c_tests COMMAND rp2350_i2c_tests)

# EepromPageStore on the library code of the RP2350 flash (iap.cpp, eepromStoreRegion.cpp) and the flash simulation
add_executable(rp2350_store_tests
    src/main.cpp
    src/test_page_store.cpp
    sim/pico_sim.cpp
    sim/flash_sim.cpp
    ${SBLIB_PATH}/src/rp2350/iap.cpp
    ${SBLIB_PATH}/src/rp2350/eepromStoreRegion.cpp
    ${SBLIB_PATH}/src/eib/eepromPageStore.cpp
)
target_include_directories(rp2350_store_tests PRIVATE sim ${SBLIB_PATH}/inc ${SBLIB_PATH}/src ${CATCH_PATH}/inc)
target_compile_definitions(rp2350_store_tests PRIVATE SBLIB_PLATFORM_DETECT_H_ SBLIB_PLATFORM_RP2350=1
    SBLIB_BOARD_RP2350_PICO2_TESTBOARD IAP_EMULATION)
target_compile_options(rp2350_store_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME rp2350_store_tests COMMAND rp2350_store_tests)

# Bus couplers that give RX inverted (PIN_EIB_RX_INVERTED of the board header, RxPolarity::Inverted of ExtraBusTimer),
# on simulated lines that invert RX (sim::invertLineRx()): all bus tests of bus 0 plus src/test_bus_rx_inverted.cpp,
# the tests of several buses (SBLIB_BUS_COUNT 2 and 3) with every line or only the further lines inverted, and pinMode()
# of the RX pins
get_target_property(_sources rp2350_bus_tests SOURCES)
get_target_property(_includes rp2350_bus_tests INCLUDE_DIRECTORIES)
get_target_property(_definitions rp2350_bus_tests COMPILE_DEFINITIONS)
add_executable(rp2350_bus_tests_rx_inverted ${_sources} src/test_bus_rx_inverted.cpp)
target_include_directories(rp2350_bus_tests_rx_inverted PRIVATE ${_includes})
target_compile_definitions(rp2350_bus_tests_rx_inverted PRIVATE ${_definitions} PIN_EIB_RX_INVERTED=1)
target_compile_options(rp2350_bus_tests_rx_inverted PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME rp2350_bus_tests_rx_inverted COMMAND rp2350_bus_tests_rx_inverted)
foreach(count 2 3)
    get_target_property(_sources rp2350_bus_tests_count${count} SOURCES)
    add_executable(rp2350_bus_tests_count${count}_rx_inverted ${_sources})
    target_include_directories(rp2350_bus_tests_count${count}_rx_inverted PRIVATE ${_includes})
    target_compile_definitions(rp2350_bus_tests_count${count}_rx_inverted PRIVATE ${_definitions}
        SBLIB_BUS_COUNT=${count} PIN_EIB_RX_INVERTED=1)
    target_compile_options(rp2350_bus_tests_count${count}_rx_inverted PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME rp2350_bus_tests_count${count}_rx_inverted COMMAND rp2350_bus_tests_count${count}_rx_inverted)
    # Mixed: bus 0 without inversion, the further lines inverted (TEST_LINES_RX_INVERTED of src/test_bus_extra.cpp)
    add_executable(rp2350_bus_tests_count${count}_rx_inverted_lines ${_sources})
    target_include_directories(rp2350_bus_tests_count${count}_rx_inverted_lines PRIVATE ${_includes})
    target_compile_definitions(rp2350_bus_tests_count${count}_rx_inverted_lines PRIVATE ${_definitions}
        SBLIB_BUS_COUNT=${count} TEST_LINES_RX_INVERTED)
    target_compile_options(rp2350_bus_tests_count${count}_rx_inverted_lines PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME rp2350_bus_tests_count${count}_rx_inverted_lines
        COMMAND rp2350_bus_tests_count${count}_rx_inverted_lines)
endforeach()
add_executable(rp2350_pin_tests_rx_inverted src/main.cpp src/test_pin_rx_inverted.cpp sim/pico_sim.cpp
    ${SBLIB_PATH}/src/rp2350/digital_pin.cpp)
target_include_directories(rp2350_pin_tests_rx_inverted PRIVATE sim ${SBLIB_PATH}/inc ${SBLIB_PATH}/src
    ${CATCH_PATH}/inc ${PICO_SDK_PIO_INCLUDE})
target_compile_definitions(rp2350_pin_tests_rx_inverted PRIVATE SBLIB_PLATFORM_DETECT_H_ SBLIB_PLATFORM_RP2350=1
    SBLIB_BOARD_RP2350_PICO2_TESTBOARD PIN_EIB_RX_INVERTED=1)
target_compile_options(rp2350_pin_tests_rx_inverted PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME rp2350_pin_tests_rx_inverted COMMAND rp2350_pin_tests_rx_inverted)
# A further bus with inverted RX, bus 0 without (SBLIB_BUS_COUNT 2)
get_target_property(_sources rp2350_pin_tests_count2 SOURCES)
list(REMOVE_ITEM _sources src/test_pin_extra_bus.cpp)
add_executable(rp2350_pin_tests_count2_rx_inverted ${_sources} src/test_pin_extra_bus_rx_inverted.cpp)
get_target_property(_includes rp2350_pin_tests_count2 INCLUDE_DIRECTORIES)
get_target_property(_definitions rp2350_pin_tests_count2 COMPILE_DEFINITIONS)
target_include_directories(rp2350_pin_tests_count2_rx_inverted PRIVATE ${_includes})
target_compile_definitions(rp2350_pin_tests_count2_rx_inverted PRIVATE ${_definitions})
target_compile_options(rp2350_pin_tests_count2_rx_inverted PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME rp2350_pin_tests_count2_rx_inverted COMMAND rp2350_pin_tests_count2_rx_inverted)

# RAM check of the interrupt path after linking (cmake/rp2350/sblib_ram_check.cmake) on objdump fixtures, a CMake script
add_test(NAME rp2350_ram_check_tests
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/ram-check/test-sblib-ram-check.cmake)

# Time limit of each CTest test, a net for a loop that never ends (the I2C tests among them). The longest test takes
# about 15 s; 300 s leave room for a slow runner. Without it a hang would end only at the time limit of the CI job.
get_directory_property(SUITE_TESTS TESTS)
set_tests_properties(${SUITE_TESTS} PROPERTIES TIMEOUT 300)
