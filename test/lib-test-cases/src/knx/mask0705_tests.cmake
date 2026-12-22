# Characterization tests of MASK0705, included by lib-test-cases.cmake
list(APPEND SBLIB_LIB_TEST_CASES_SRC
        src/knx/mask07xx_test_helpers.h
        src/knx/mask07xx_memory_helpers.h
        src/knx/mask0705_fixture.h
        src/knx/test_mask0705_memory.cpp
        src/knx/test_mask0705_tables.cpp
        src/knx/test_mask0705_properties.cpp
        src/knx/test_mask0705_persistence.cpp
        src/knx/test_mask0705_master_reset.cpp
        src/knx/test_mask0705_send.cpp
        src/knx/test_mask0705_receive.cpp
)
