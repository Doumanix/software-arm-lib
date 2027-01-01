cmake_minimum_required(VERSION 3.28)

# sbfwd - the forwarding core of couplers and routers, next to the sblib: the network layer of a coupler (KNX 03_03_03
# 2.4.2.4), the filter table and the interface of the ports. Only couplers and routers link it, a classic device links
# the sblib alone and stays as it is. sbfwd is meant for the RP2350, not for the LPC1115: its filter table alone needs
# 8 KiB, all the RAM of the LPC1115.
#
# Usage: add the sblib first, set SBFWD_SBLIB_TARGET to its target (sblib_rp2350, sblib_arm, sblib_x64, ...) and add
# this folder. sbfwd uses the headers and the definitions of that target (SBLIB_MAX_APDU_LENGTH, platform).
project(sbfwd LANGUAGES CXX)

if(NOT DEFINED SBFWD_SBLIB_TARGET OR NOT TARGET ${SBFWD_SBLIB_TARGET})
    message(FATAL_ERROR "sbfwd: set SBFWD_SBLIB_TARGET to the sblib target of the build (e.g. sblib_rp2350)")
endif()

add_library(sbfwd STATIC
    inc/sbfwd/coupler_network_layer.h
    inc/sbfwd/forwarder.h
    inc/sbfwd/forwarding_port.h
    inc/sbfwd/frame_queue.h
    inc/sbfwd/group_filter_table.h
    inc/sbfwd/router_parameter_codec.h
    src/coupler_network_layer.cpp
    src/forwarder.cpp
    src/forwarding_port.cpp
    src/frame_queue.cpp
    src/group_filter_table.cpp
    src/router_parameter_codec.cpp
)
target_include_directories(sbfwd PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/inc)
target_link_libraries(sbfwd PUBLIC ${SBFWD_SBLIB_TARGET})
target_compile_features(sbfwd PUBLIC cxx_std_17)
# As the sblib on the RP2350: one section per function, so that --gc-sections drops the unused ones
if(SBLIB_MCU STREQUAL "RP2350" AND NOT PICO_NO_GC_SECTIONS)
    target_compile_options(sbfwd PRIVATE -ffunction-sections -fdata-sections)
endif()

# sbfwd_tp - the TP port: a port of the forwarding core over a Bus of the sblib. It needs the bus hooks
# SBLIB_BUS_ACK_FILTER, SBLIB_BUS_SEND_RESULT and SBLIB_BUS_SEND_KEEP_SOURCE of that sblib target; without them there is
# no target sbfwd_tp. Only for the RP2350 and the host tests (x64), not for the LPC1115 (see sbfwd above).
set(SBFWD_TP_SBLIB_TARGETS sblib_rp2350 sblib_x64)
if(SBFWD_SBLIB_TARGET IN_LIST SBFWD_TP_SBLIB_TARGETS AND SBLIB_BUS_ACK_FILTER AND SBLIB_BUS_SEND_RESULT AND
   SBLIB_BUS_SEND_KEEP_SOURCE)
    add_library(sbfwd_tp STATIC
        inc/sbfwd/tp_port.h
        src/tp_port.cpp
    )
    target_link_libraries(sbfwd_tp PUBLIC sbfwd ${SBFWD_SBLIB_TARGET})
    if(SBLIB_MCU STREQUAL "RP2350" AND NOT PICO_NO_GC_SECTIONS)
        target_compile_options(sbfwd_tp PRIVATE -ffunction-sections -fdata-sections)
    endif()
endif()
