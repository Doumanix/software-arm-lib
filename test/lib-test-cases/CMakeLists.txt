cmake_minimum_required(VERSION 3.28)

project(lib-test-cases LANGUAGES CXX)

set(CMAKE_VERBOSE_MAKEFILE ON CACHE BOOL "Enable verbose output from the build system")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # Creates compile_commands.json file for easier debugging and IDE support

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CATCH_PATH "${CMAKE_SOURCE_DIR}/../../Catch" CACHE PATH "Path to the Catch project")
set(SBLIB_PATH "${CMAKE_SOURCE_DIR}/../../sblib" CACHE PATH "Path to the sblib project")
set(SBLIB_TEST_PATH "${CMAKE_SOURCE_DIR}/../sblib" CACHE PATH "Path to the sblib-test project")
set(SBFWD_PATH "${CMAKE_SOURCE_DIR}/../../sbfwd" CACHE PATH "Path to the forwarding core sbfwd")

if (NOT EXISTS "${CATCH_PATH}")
    message(FATAL_ERROR "Catch project not found. Check setting of CATCH_PATH (${CATCH_PATH})")
endif()

if (NOT EXISTS "${SBLIB_PATH}")
    message(FATAL_ERROR "sblib project not found. Check setting of SBLIB_PATH (${SBLIB_PATH})")
endif()

if (NOT EXISTS "${SBLIB_TEST_PATH}")
    message(FATAL_ERROR "sblib-test project not found. Check setting of SBLIB_TEST_PATH (${SBLIB_TEST_PATH})")
endif()

option(SBLIB_TEST_ACCESS_PROFILE "Build the x64 target with the memory access profile" OFF)
option(SBLIB_TEST_NO_EEPROM_POINTER "Build the x64 target without pointers into the user EEPROM" OFF)

# Enable testing
include(CTest)

include(${CATCH_PATH}/catch.cmake)                # add catch.hpp
include(${CMAKE_SOURCE_DIR}/lib-test-cases.cmake) # add all test cases

set(SBLIB_TEST_CASE_SRC
    ${SBLIB_CATCH_SRC}
    ${SBLIB_LIB_TEST_CASES_SRC}
)

# Create targets
set(TARGET_X86 ${PROJECT_NAME}_x86)
set(TARGET_X64 ${PROJECT_NAME}_x64)
add_executable(${TARGET_X86} ${SBLIB_TEST_CASE_SRC})
add_executable(${TARGET_X64} ${SBLIB_TEST_CASE_SRC})

# Add include directories for targets
foreach(target ${TARGET_X86} ${TARGET_X64})
    target_include_directories(${target} PUBLIC
        ${CATCH_PATH}/inc          # catch
        ${SBLIB_PATH}/inc          # sblib
        ${SBLIB_TEST_PATH}/inc     # sblib-test
        ${SBLIB_TEST_PATH}/cpu-emu # sblib-test cpu emulation
    )
endforeach()

# definitions for all targets
add_compile_definitions(
    IAP_EMULATION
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

# Host tests of the RP2350 MemMapper code path: wide allocation-table entries plus a larger
# simulated flash. Set by the x64_rp preset; reaches the sblib subdirectory like IAP_EMULATION.
if(SBLIB_MEMMAPPER_LARGE_INDICES)
    add_compile_definitions(MEMMAPPER_LARGE_INDICES)
endif()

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

foreach(target ${TARGET_X86} ${TARGET_X64})
    target_compile_options(${target} PRIVATE
        -Wall -Wlogical-op -Woverloaded-virtual -Wextra -pedantic
        # todo warnings to enable in future
        # -Wconversion
        -fmessage-length=0
        -g3
        $<$<CONFIG:Debug>: -O0>
        $<$<CONFIG:Release>: -Os>
    )
endforeach()

# Every elapsed() of the code under test runs the wait hooks: the peripheral models and the simulated time advance in
# the waiting thread, see test/sblib/cpu-emu/wait_hook.h
foreach(target ${TARGET_X86} ${TARGET_X64})
    target_sources(${target} PRIVATE src/elapsed_wait_hook.cpp)
    target_link_options(${target} PRIVATE -Wl,--wrap=_Z7elapsedj)
endforeach()

foreach(target ${TARGET_X86} ${TARGET_X64})
    target_link_options(${target} PRIVATE
        #-fuse-ld=lld
#        $<$<CONFIG:Release>:-flto>
#        $<$<CONFIG:Release>:-ffat-lto-objects>
        $<$<CONFIG:Release>:-Os>
        #$<$<CONFIG:Debug>: >
    )
endforeach()

# Check if building for 32bit architecture
if(SBLIB_ARCHITECTURE STREQUAL "x86")
    message(NOTICE "Configuring ${PROJECT_NAME} for x86 architecture.")
    add_subdirectory(${SBLIB_TEST_PATH} sblib-test_x86)
    target_compile_options(${TARGET_X86} PUBLIC
        -m32
    )
    target_link_options(${TARGET_X86} PRIVATE
        -m32
    )
    target_link_libraries(${TARGET_X86} sblib-test_x86)

    # fatalError() throws instead of looping forever, a test case can expect it (as for x64)
    target_sources(${TARGET_X86} PRIVATE src/fatal_error_throws.cpp)
    target_compile_definitions(${TARGET_X86} PRIVATE SBLIB_TEST_FATAL_ERROR_THROWS)
    target_link_options(${TARGET_X86} PRIVATE -Wl,--wrap=_Z10fatalErrorv)

    # Register test to run with JUnit XML output
    add_test(NAME ${TARGET_X86}_junit
        COMMAND ${TARGET_X86} --reporter junit --out $<TARGET_FILE_DIR:${TARGET_X86}>/${TARGET_X86}_result.xml
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_X86}>
    )
    # The same tests with the user EEPROM of MASK0701 in the flash instead of the RAM mirror (UserEepromFlash)
    add_test(NAME ${TARGET_X86}_flash_junit
        COMMAND ${TARGET_X86} --reporter junit --out $<TARGET_FILE_DIR:${TARGET_X86}>/${TARGET_X86}_flash_result.xml
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_X86}>
    )
    set_tests_properties(${TARGET_X86}_flash_junit PROPERTIES ENVIRONMENT SBLIB_TEST_USER_EEPROM=flash)
    # ... and in an emulated SPI EEPROM M95512-R (UserEepromSpi)
    add_test(NAME ${TARGET_X86}_spi_junit
        COMMAND ${TARGET_X86} --reporter junit --out $<TARGET_FILE_DIR:${TARGET_X86}>/${TARGET_X86}_spi_result.xml
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_X86}>
    )
    set_tests_properties(${TARGET_X86}_spi_junit PROPERTIES ENVIRONMENT SBLIB_TEST_USER_EEPROM=spi)
    # ... and in the power fail safe store in the flash (UserEepromStore)
    add_test(NAME ${TARGET_X86}_store_junit
        COMMAND ${TARGET_X86} --reporter junit --out $<TARGET_FILE_DIR:${TARGET_X86}>/${TARGET_X86}_store_result.xml
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_X86}>
    )
    set_tests_properties(${TARGET_X86}_store_junit PROPERTIES ENVIRONMENT SBLIB_TEST_USER_EEPROM=store)

# Check if building for 64bit architecture
elseif(SBLIB_ARCHITECTURE STREQUAL "x64")
    message(NOTICE "Configuring ${PROJECT_NAME} for x64 architecture.")
#    target_include_directories(${TARGET_X64} PRIVATE ${INCLUDE_DIRECTORIES})
    add_subdirectory(${SBLIB_TEST_PATH} sblib-test_x64)
    target_compile_options(${TARGET_X64} PRIVATE
        -m64
    )
    target_link_options(${TARGET_X64} PRIVATE 
        -m64
    )
    target_link_libraries(${TARGET_X64} sblib-test_x64)

    # A float that does not fit in the target integer type (NaN, infinity, out of range) is undefined behavior. x64 gives
    # 0x80000000 and hides it, the ARM libgcc gives other values. Trap in the tests and in the sblib sources.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        foreach(target ${TARGET_X64} sblib_x64)
            target_compile_options(${target} PRIVATE
                -fsanitize=float-cast-overflow
                -fsanitize=alignment # x64 allows unaligned accesses, the Cortex-M0 does not: trap them
                -fsanitize-undefined-trap-on-error
            )
        endforeach()
        target_link_options(${TARGET_X64} PRIVATE
            -fsanitize=float-cast-overflow
            -fsanitize-undefined-trap-on-error
        )
    endif()

    # Count every memory access of the sblib, see test/sblib/inc/access_profile.h
    if(SBLIB_TEST_ACCESS_PROFILE)
        target_compile_options(sblib_x64 PRIVATE
            -fsanitize=kernel-address
            --param=asan-instrumentation-with-call-threshold=0
            --param=asan-stack=0
            --param=asan-globals=0
        )
        target_sources(${TARGET_X64} PRIVATE
            ${SBLIB_TEST_PATH}/inc/access_profile.h
            ${SBLIB_TEST_PATH}/src/access_profile.cpp
            src/knx/test_mask0701_profile.cpp
        )
        target_link_options(${TARGET_X64} PRIVATE
            -Wl,--wrap=memcpy,--wrap=memmove,--wrap=memset
        )
    endif()

    # fatalError() throws instead of looping forever, a test case can expect it
    target_sources(${TARGET_X64} PRIVATE src/fatal_error_throws.cpp)
    target_compile_definitions(${TARGET_X64} PRIVATE SBLIB_TEST_FATAL_ERROR_THROWS)
    target_link_options(${TARGET_X64} PRIVATE -Wl,--wrap=_Z10fatalErrorv)

    # Preset x64_nomirror: operator[] and userMemoryPtr() on the user EEPROM fail the test case.
    # Only the suites of the pointer free path run: MASK0701 and BCU2 tables, properties, memory services and reception.
    # Not selected: BCU1 and System B (they keep the mirror) and test cases which check their result through a pointer.
    # The selected test cases carry the tag [no_eeprom_pointer], and the MASK07xx address tables [addr_tables_mask07xx].
    set(TEST_CASES_SELECTION "")
    if(SBLIB_TEST_NO_EEPROM_POINTER)
        target_sources(${TARGET_X64} PRIVATE src/knx/no_eeprom_pointer.cpp)
        target_link_options(${TARGET_X64} PRIVATE
            -Wl,--wrap=_ZNK10UserEepromixEj,--wrap=_ZN10UserEepromixEj,--wrap=_ZNK10BcuDefault13userMemoryPtrEj
        )
        set(TEST_CASES_SELECTION "[no_eeprom_pointer],[addr_tables_mask07xx]")
    endif()

    # Register test to run with JUnit XML output
    add_test(NAME ${TARGET_X64}_junit
        COMMAND ${TARGET_X64} ${TEST_CASES_SELECTION}
                --reporter junit --out $<TARGET_FILE_DIR:${TARGET_X64}>/${TARGET_X64}_result.xml
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_X64}>
    )
    # The same tests with the user EEPROM of MASK0701 in the flash instead of the RAM mirror (UserEepromFlash),
    # in every x64 preset (also x64_lf254, x64_rp) apart from x64_nomirror: both check the pointer free path of
    # MASK0701, a backend without mirror ends a pointer access in fatalError(). x64_nomirror checks it with the mirror
    # and its selection, without the selection the backends would also run BCU1 and System B, which keep the mirror.
    if(NOT SBLIB_TEST_NO_EEPROM_POINTER)
        add_test(NAME ${TARGET_X64}_flash_junit
            COMMAND ${TARGET_X64} --reporter junit --out $<TARGET_FILE_DIR:${TARGET_X64}>/${TARGET_X64}_flash_result.xml
            WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_X64}>
        )
        set_tests_properties(${TARGET_X64}_flash_junit PROPERTIES ENVIRONMENT SBLIB_TEST_USER_EEPROM=flash)
        # ... and in an emulated SPI EEPROM M95512-R (UserEepromSpi)
        add_test(NAME ${TARGET_X64}_spi_junit
            COMMAND ${TARGET_X64} --reporter junit --out $<TARGET_FILE_DIR:${TARGET_X64}>/${TARGET_X64}_spi_result.xml
            WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_X64}>
        )
        set_tests_properties(${TARGET_X64}_spi_junit PROPERTIES ENVIRONMENT SBLIB_TEST_USER_EEPROM=spi)
        # ... and in the power fail safe store in the flash (UserEepromStore)
        add_test(NAME ${TARGET_X64}_store_junit
            COMMAND ${TARGET_X64} --reporter junit --out $<TARGET_FILE_DIR:${TARGET_X64}>/${TARGET_X64}_store_result.xml
            WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_X64}>
        )
        set_tests_properties(${TARGET_X64}_store_junit PROPERTIES ENVIRONMENT SBLIB_TEST_USER_EEPROM=store)
    endif()

    # The System B core without the BCU: the sources of the core are compiled into this target, the lib basics they
    # need (e.g. reverse_copy.cpp) come from the static library, which adds only the objects that resolve a
    # reference. The map file lists them ("Archive member included"): no bus, BCU, properties or user EEPROM classes.
    # Built with lib-test-cases_x64, so every x64 preset runs it.
    set(SYSTEMB_CORE_SRC
        ${SBLIB_PATH}/src/eib/systemb/systemb_properties.cpp
        ${SBLIB_PATH}/src/eib/systemb/systemb_property_object_list.cpp
        ${SBLIB_PATH}/src/eib/systemb/systemb_property_object_list_extended.cpp
        ${SBLIB_PATH}/src/eib/systemb/systemb_services.cpp
        ${SBLIB_PATH}/src/eib/systemb/systemb_services_extended.cpp
        ${SBLIB_PATH}/src/eib/systemb/systemb_services_extended_memory.cpp
        ${SBLIB_PATH}/src/eib/systemb/systemb_services_broadcast.cpp
        ${SBLIB_PATH}/src/eib/systemb/systemb_services_coupler.cpp
        ${SBLIB_PATH}/src/eib/systemb/systemb_store.cpp
        ${SBLIB_PATH}/src/eib/systemb/systemb_transport.cpp
    )
    set(TARGET_SYSTEMB_CORE systemb-core-test_x64)
    add_executable(${TARGET_SYSTEMB_CORE}
        ${SBLIB_CATCH_SRC}
        src/systemb_core_main.cpp
        src/test_systemb_core_without_bcu.cpp
        src/test_systemb_services_individual_address.cpp
        src/test_systemb_services_serial_number.cpp
        src/test_systemb_transport.cpp
        src/fatal_error_throws.cpp
        ${SYSTEMB_CORE_SRC}
    )
    # The same core with the write guard (SBLIB_SYSTEMB_WRITE_GUARD): the option changes the host interface of the
    # core, so only this target defines it, the library and the other targets are built without it
    set(TARGET_SYSTEMB_WRITE_GUARD systemb-write-guard-test_x64)
    add_executable(${TARGET_SYSTEMB_WRITE_GUARD}
        ${SBLIB_CATCH_SRC}
        src/systemb_core_main.cpp
        src/test_systemb_services_write_guard.cpp
        src/fatal_error_throws.cpp
        ${SYSTEMB_CORE_SRC}
    )
    if(SBLIB_SYSTEMB_EXTENDED_SERVICES)
        target_sources(${TARGET_SYSTEMB_WRITE_GUARD} PRIVATE src/test_systemb_services_write_guard_extended.cpp)
    endif()
    target_compile_definitions(${TARGET_SYSTEMB_WRITE_GUARD} PRIVATE SBLIB_SYSTEMB_WRITE_GUARD)
    # The same core with the coupler services (SBLIB_SYSTEMB_COUPLER_SERVICES) and the write guard, so that the tests
    # see how often a service asks the host
    set(TARGET_SYSTEMB_COUPLER systemb-coupler-test_x64)
    add_executable(${TARGET_SYSTEMB_COUPLER}
        ${SBLIB_CATCH_SRC}
        src/systemb_core_main.cpp
        src/test_systemb_services_coupler.cpp
        src/test_systemb_transport_coupler.cpp
        src/fatal_error_throws.cpp
        ${SYSTEMB_CORE_SRC}
    )
    target_compile_definitions(${TARGET_SYSTEMB_COUPLER} PRIVATE
        SBLIB_SYSTEMB_COUPLER_SERVICES SBLIB_SYSTEMB_WRITE_GUARD)
    # with the extended services too, all three options are built together, as the core of a router is
    if(SBLIB_SYSTEMB_EXTENDED_SERVICES)
        target_sources(${TARGET_SYSTEMB_COUPLER} PRIVATE src/test_systemb_services_function_property_coupler.cpp)
    endif()
    foreach(target ${TARGET_SYSTEMB_CORE} ${TARGET_SYSTEMB_WRITE_GUARD} ${TARGET_SYSTEMB_COUPLER})
        target_include_directories(${target} PRIVATE
            ${CATCH_PATH}/inc
            ${SBLIB_PATH}/inc
            ${SBLIB_TEST_PATH}/inc
        )
        target_compile_options(${target} PRIVATE -m64 -Wall -Wextra -pedantic -g3 $<$<CONFIG:Debug>:-O0>
                               $<$<CONFIG:Release>:-Os>)
        target_compile_definitions(${target} PRIVATE SBLIB_TEST_FATAL_ERROR_THROWS)
        target_link_options(${target} PRIVATE -m64 -Wl,--wrap=_Z10fatalErrorv
                            -Wl,-Map=$<TARGET_FILE_DIR:${target}>/${target}.map)
        # the CPU emulation of sblib-test_x64 serves objects of sblib_x64, so it is named again behind it
        target_link_libraries(${target} sblib-test_x64 sblib_x64 sblib-test_x64)
        add_dependencies(${TARGET_X64} ${target})
    endforeach()

    # The forwarding core of couplers and routers (sbfwd, next to the sblib) on its own: its target from its folder,
    # with the headers and definitions of sblib_x64, no BCU and no bus. Built with lib-test-cases_x64, so every x64
    # preset runs it.
    set(SBFWD_SBLIB_TARGET sblib_x64)
    add_subdirectory(${SBFWD_PATH} sbfwd_x64)
    target_compile_options(sbfwd PRIVATE -m64 -Wall -Wextra -pedantic -g3 $<$<CONFIG:Debug>:-O0>
                           $<$<CONFIG:Release>:-Os>)
    # The TP port exists only with the bus hooks it needs (preset x64_bus_options). Its tests run a coupler of two TP
    # ports on the bus line model with the BCU of a fixture, so they are part of lib-test-cases_x64.
    if(TARGET sbfwd_tp)
        target_compile_options(sbfwd_tp PRIVATE -m64 -Wall -Wextra -pedantic -g3 $<$<CONFIG:Debug>:-O0>
                               $<$<CONFIG:Release>:-Os>)
        target_sources(${TARGET_X64} PRIVATE src/sbfwd/test_forwarder.cpp src/sbfwd/test_tp_port.cpp)
        target_link_libraries(${TARGET_X64} sbfwd_tp)
    endif()
    set(TARGET_SBFWD sbfwd-test_x64)
    add_executable(${TARGET_SBFWD}
        ${SBLIB_CATCH_SRC}
        src/sbfwd/sbfwd_test_main.cpp
        src/sbfwd/test_coupler_network_layer.cpp
        src/sbfwd/test_group_filter_table.cpp
        src/sbfwd/test_router_parameter_codec.cpp
    )
    target_include_directories(${TARGET_SBFWD} PRIVATE ${CATCH_PATH}/inc)
    target_compile_options(${TARGET_SBFWD} PRIVATE -m64 -Wall -Wextra -pedantic -g3 $<$<CONFIG:Debug>:-O0>
                           $<$<CONFIG:Release>:-Os>)
    target_link_options(${TARGET_SBFWD} PRIVATE -m64)
    target_link_libraries(${TARGET_SBFWD} sbfwd)
    add_test(NAME ${TARGET_SBFWD}_junit
        COMMAND ${TARGET_SBFWD} --reporter junit --out $<TARGET_FILE_DIR:${TARGET_SBFWD}>/${TARGET_SBFWD}_result.xml
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_SBFWD}>
    )
    add_dependencies(${TARGET_X64} ${TARGET_SBFWD})
    add_test(NAME ${TARGET_SYSTEMB_CORE}_junit
        COMMAND ${TARGET_SYSTEMB_CORE}
                --reporter junit --out $<TARGET_FILE_DIR:${TARGET_SYSTEMB_CORE}>/${TARGET_SYSTEMB_CORE}_result.xml
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_SYSTEMB_CORE}>
    )
    add_test(NAME ${TARGET_SYSTEMB_WRITE_GUARD}_junit
        COMMAND ${TARGET_SYSTEMB_WRITE_GUARD} --reporter junit
                --out $<TARGET_FILE_DIR:${TARGET_SYSTEMB_WRITE_GUARD}>/${TARGET_SYSTEMB_WRITE_GUARD}_result.xml
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_SYSTEMB_WRITE_GUARD}>
    )
    add_test(NAME ${TARGET_SYSTEMB_COUPLER}_junit
        COMMAND ${TARGET_SYSTEMB_COUPLER} --reporter junit
                --out $<TARGET_FILE_DIR:${TARGET_SYSTEMB_COUPLER}>/${TARGET_SYSTEMB_COUPLER}_result.xml
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${TARGET_SYSTEMB_COUPLER}>
    )
else()
    message(FATAL_ERROR "Unknown architecture ${SBLIB_ARCHITECTURE}. (project ${PROJECT_NAME})")
endif()

# The DHT tests model the sensor line in the reads of the driver, which has no wait between them: dht.cpp calls a
# __asan_* function before each load and store (-fsanitize=address in outline mode, without its runtime), and
# src/test_dht.cpp implements them. The same as the access profile above, but clang-tidy does not take
# -fsanitize=kernel-address for the MinGW target. GCC only, and not with the access profile, which implements these
# functions itself. The sblib always defines sblib_x86 and sblib_x64 in one directory: the source property set there
# holds for the target of either architecture.
if((CMAKE_CXX_COMPILER_ID STREQUAL "GNU") AND (NOT SBLIB_TEST_ACCESS_PROFILE))
    cmake_path(SET DHT_SOURCE NORMALIZE "${SBLIB_PATH}/src/sensors/dht.cpp")
    set(DHT_INSTRUMENTATION
        -fsanitize=address -fsanitize-recover=address
        --param=asan-instrumentation-with-call-threshold=0 --param=asan-stack=0 --param=asan-globals=0
    )
    set_source_files_properties(${DHT_SOURCE} TARGET_DIRECTORY sblib_x64
        PROPERTIES COMPILE_OPTIONS "${DHT_INSTRUMENTATION}"
    )
    foreach(target ${TARGET_X86} ${TARGET_X64})
        target_sources(${target} PRIVATE src/test_dht.cpp)
    endforeach()
endif()

# Time limit of each CTest test, a net for a loop of the code under test that runs no wait hook: the I2C bus model
# ends a call with too many waits itself, with the test case in its message (cpu-emu/i2c_bus_model.h). A run of the
# whole suite takes about 30 s; 300 s leave room for a slow runner and end a hang well before the default of 1500 s.
get_directory_property(SUITE_TESTS TESTS)
set_tests_properties(${SUITE_TESTS} PROPERTIES TIMEOUT 300)
