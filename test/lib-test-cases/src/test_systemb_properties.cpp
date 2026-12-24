/*
 * Tests for SystemBProperties, the interface objects 0 to 5 of the System B core, through a PropertyObjectList with a
 * store on a RAM mirror and a fake host.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <sblib/eib/systemb/host.h>
#include <sblib/eib/systemb/layout.h>
#include <sblib/eib/systemb/persist.h>
#include <sblib/eib/systemb/properties.h>
#include <sblib/eib/systemb/property_object_list.h>
#include <sblib/eib/systemb/store.h>
#include <cstdint>
#include <cstring>
#include <catch.hpp>

namespace
{
    // A layout of the test, the store takes any layout (layout.h): 1 KiB from 1000h, the head in front of the
    // allocation range 1200h..13FFh. The MCB field holds 1, 1, 1, 3 and 1 elements of 8 octets (KNX 03_05_01 Table
    // 12) from 20h to 58h, the 5 segment sizes of 4 octets end at 6Ch, the 5 error codes at 71h, the 3 keys of 4
    // octets (03_03_07 3.5.8) from 74h at 80h. The values of the device object and of the application programs follow
    // from 80h on, each with the size of its property type (03_07_03 4).
    constexpr uint32_t START = 0x1000;
    constexpr uint32_t SIZE = 0x400;
    constexpr uint32_t ALLOCATION_START = 0x1200;
    constexpr uint32_t ALLOCATION_END = 0x1400;
    constexpr uint32_t ERROR_CODE_OFFSET = 0x6C;
    constexpr uint32_t MCB_FIELD_OFFSET = 0x20;
    constexpr uint32_t TABLE_ADDR_OFFSET_0 = 0x08;

    constexpr SystemBLayout LAYOUT = {START,
                                      SIZE,
                                      ALLOCATION_START,
                                      ALLOCATION_END,
                                      0x00,
                                      SystemBProperties::OBJECT_COUNT,
                                      {TABLE_ADDR_OFFSET_0, 0x0A, 0x0C, 0x0E, 0x10},
                                      MCB_FIELD_OFFSET,
                                      {1, 1, 1, 3, 1},
                                      0x58,
                                      ERROR_CODE_OFFSET,
                                      0x74,
                                      3};

    constexpr uint32_t PORT_CONFIGURATION_OFFSET = 0x82;
    constexpr uint32_t SERIAL_NUMBER_OFFSET = 0x88;
    constexpr uint32_t HARDWARE_TYPE_OFFSET = 0x8E;
    constexpr uint32_t PROGRAM1_VERSION_OFFSET = 0xA0;

    // in the order of SystemBValue
    constexpr SystemBValueOffsets VALUE_OFFSETS = {{0x80, PORT_CONFIGURATION_OFFSET, 0x83, 0x84, 0x86,
                                                    SERIAL_NUMBER_OFFSET, HARDWARE_TYPE_OFFSET, 0x94,
                                                    PROGRAM1_VERSION_OFFSET, 0xA5, 0xA8, 0xAD}};

    // interface objects of System B (KNX 03_05_03 3.9.3.3)
    constexpr uint8_t DEVICE_OBJECT = 0;
    constexpr uint8_t ADDRESS_TABLE = 1;
    constexpr uint8_t ASSOCIATION_TABLE = 2;
    constexpr uint8_t GROUP_OBJECT_TABLE = 3;
    constexpr uint8_t APPLICATION_PROGRAM_1 = 4;
    constexpr uint8_t APPLICATION_PROGRAM_2 = 5;
    constexpr uint8_t USER_OBJECT = 6; //!< the object the test appends behind the objects 0 to 5

    // tables of the store (layout.h): address table, association table, group object table, application program 1
    constexpr uint32_t ADDRESS_TABLE_IDX = 0;
    constexpr uint32_t ASSOCIATION_TABLE_IDX = 1;
    constexpr uint32_t GROUP_OBJECT_TABLE_IDX = 2;
    constexpr uint32_t APPLICATION_PROGRAM_1_IDX = 3;
    constexpr uint32_t PROGRAM_1_MCB_ELEMENTS = 3; //!< MCB elements of the application program 1 in LAYOUT
    constexpr uint8_t RAM_VALUE_COUNT = 3;          //!< values of SystemBRamValue

    // load states (KNX 03_05_01 4.23.2.3.1 Table 92) and run states (4.24.2.3.1 Table 95)
    constexpr uint8_t UNLOADED = 0;
    constexpr uint8_t LOADED = 1;
    constexpr uint8_t LOADING = 2;
    constexpr uint8_t RUNNING = 1;
    constexpr uint8_t TERMINATED = 3;

    // access octet of the description: read level in bit 7..4, write level in bit 3..0 (KNX 03_03_07 3.4.3.2)
    constexpr uint8_t ACCESS_3_X = 0x30;
    constexpr uint8_t ACCESS_3_3 = 0x33;
    constexpr uint8_t ACCESS_3_1 = 0x31;
    constexpr uint8_t WRITE_ENABLE = 0x80; //!< bit 7 of the type octet of the description (KNX 03_03_07 3.4.3.2)

    constexpr uint8_t VALUE_CAPACITY = 10;     //!< value octets of a standard frame (KNX 03_03_07 3.4.4.1)
    constexpr int LOAD_CONTROL_LENGTH = 10;    //!< PID_LOAD_STATE_CONTROL write (KNX 03_05_01 4.2.5)
    constexpr uint8_t LOAD_EVENT_START = 0x01; //!< Start Loading (KNX 03_05_01 4.23.2.3.2 Table 93)
    constexpr uint8_t RUN_EVENT_RESTART = 1;   //!< run state event Restart (KNX 03_05_01 4.24.2.3.2 Table 96)
    constexpr uint8_t RUN_EVENT_STOP = 2;      //!< run state event Stop (KNX 03_05_01 4.24.2.3.2 Table 96)
    constexpr uint32_t MCB_ELEMENT_SIZE = 8;   //!< KNX 03_05_01 Table 12
    // the CRC is the last 2 octets of an MCB element, high octet first (KNX 03_05_01 v01.10.01 Table 12)
    constexpr uint32_t MCB_CRC_HIGH_INDEX = 6;
    constexpr uint32_t MCB_CRC_LOW_INDEX = 7;
    constexpr uint32_t BITS_PER_OCTET = 8;
    // Load Completed and Additional Load Controls (KNX 03_05_01 v01.10.01 4.23.2.3.2 Table 93); the Data Relative
    // Allocation has the subtype 0Bh and the requested size in 4 octets behind it, big endian (03_05_02 v02.01.02
    // 3.31.3.4 p. 141)
    constexpr uint8_t LOAD_EVENT_COMPLETED = 0x02;
    constexpr uint8_t LOAD_EVENT_ADDITIONAL = 0x03;
    constexpr uint8_t SEGMENT_DATA_RELATIVE_ALLOCATION = 0x0B;
    constexpr uint32_t ALLOCATION_SIZE_LOW_INDEX = 5;
    constexpr uint32_t ALLOCATION_MODE_INDEX = 6; //!< the mode and the fill octet follow the size (p. 141)
    constexpr uint32_t ALLOCATION_FILL_INDEX = 7;
    constexpr uint32_t TABLE_LENGTH_SIZE = 2;  //!< length field of the association table (03_05_01 4.17.5.2.5)
    constexpr uint32_t ASSOCIATION_SIZE = 4;   //!< an entry of the association table (03_05_01 4.17.5.2.5 Table 82)

    /** Persist of the test: copies the writes into the mirror */
    class MirrorPersist final : public SystemBPersist
    {
    public:
        bool load(uint8_t* /* mirror */, const uint32_t /* size */) override { return true; }

        bool write(uint8_t* mirror, const uint32_t offset, const uint8_t* src, const uint32_t count) override
        {
            memcpy(mirror + offset, src, count);
            return true;
        }

        bool save(const uint8_t* /* mirror */, const uint32_t /* size */) override { return true; }
    };

    /** Host of the test: keeps the load states, the volatile values and the tables, counts the effects */
    class FakeHost final : public SystemBHost
    {
    public:
        uint8_t loadState(const uint8_t objectIdx) const override { return loadStates[objectIdx]; }

        uint8_t storeLoadState(const uint8_t objectIdx, const uint8_t state) override
        {
            loadStates[objectIdx] = state;
            return state;
        }

        bool applicationLoaded() const override { return loadStates[APPLICATION_PROGRAM_1] == LOADED; }

        void userMemoryWriteFailed() const override { writeFailures++; }

        bool programmingMode() override { return programming; }

        bool setProgrammingMode(const bool newMode) override
        {
            programming = newMode;
            return true;
        }

        void requestRestart(const RestartType type) override
        {
            restarts++;
            restartType = type;
        }

        uint8_t ramValue(const SystemBRamValue value) const override { return ram[static_cast<uint8_t>(value)]; }

        void setRamValue(const SystemBRamValue value, const uint8_t octet) override
        {
            ram[static_cast<uint8_t>(value)] = octet;
        }

        bool readTable(const uint8_t objectIdx, const uint32_t offset, uint8_t* buffer, const uint32_t length) override
        {
            if ((objectIdx != ASSOCIATION_TABLE) || (offset + length > sizeof(associationTable)))
            {
                return false;
            }
            memcpy(buffer, associationTable + offset, length);
            return true;
        }

        uint8_t loadStates[SystemBProperties::OBJECT_COUNT] = {};
        uint8_t ram[RAM_VALUE_COUNT] = {};
        bool programming = false;
        mutable int writeFailures = 0;
        int restarts = 0;
        RestartType restartType = RestartType::None;
        /// the association table of the test: 2 entries (length big endian, then TSAP and ASAP, 03_05_01 Table 82)
        uint8_t associationTable[TABLE_LENGTH_SIZE + 2 * ASSOCIATION_SIZE] = {0x00, 0x02, 0x00, 0x01, 0x00, 0x00,
                                                                              0x00, 0x02, 0x00, 0x01};
    };

    /** The objects 0 to 5 of the core in a list, with a response buffer */
    struct CoreFixture
    {
        uint8_t mirror[SIZE] = {};
        MirrorPersist persist;
        SystemBStore store{LAYOUT, mirror, &persist};
        FakeHost host;
        SystemBProperties properties{store, host, VALUE_OFFSETS};
        PropertyObjectList list{properties.objects(), SystemBProperties::OBJECT_COUNT};
        uint8_t value[VALUE_CAPACITY] = {};
        PropertyResponse response{value, VALUE_CAPACITY, 0, 0};
        PropertyDescription description{};
    };
} // namespace

// KNX 06 Profiles A.2.3 (07B0h): PID_SERIAL_NUMBER is 3/x, PID_HARDWARE_TYPE is 3/1; PDT_GENERIC_06 is sent in the
// stored order (03_07_03 4)
TEST_CASE("SystemBProperties device object: serial number and hardware type", "[systemb][properties]")
{
    CoreFixture f;
    const uint8_t serial[6] = {0x00, 0x4C, 0x11, 0x22, 0x33, 0x44};
    REQUIRE(f.store.write(START + SERIAL_NUMBER_OFFSET, serial, sizeof(serial)));

    REQUIRE(f.list.valueRead(DEVICE_OBJECT, Pid::SerialNumber, 1, 1, f.response));
    CHECK(f.response.length == sizeof(serial));
    CHECK(memcmp(f.value, serial, sizeof(serial)) == 0);
    REQUIRE(f.list.descriptionRead(DEVICE_OBJECT, Pid::SerialNumber, 0, f.description));
    CHECK(f.description.access == ACCESS_3_X);
    CHECK(f.description.type == static_cast<uint8_t>(Pdt::Generic06));

    const uint8_t hardwareType[6] = {0x00, 0x00, 0x00, 0x00, 0x12, 0x34};
    REQUIRE(f.list.valueWrite(DEVICE_OBJECT, Pid::HardwareType, 1, 1, hardwareType, sizeof(hardwareType),
                              f.response));
    uint8_t stored[6] = {};
    REQUIRE(f.store.read(START + HARDWARE_TYPE_OFFSET, stored, sizeof(stored)));
    CHECK(memcmp(stored, hardwareType, sizeof(stored)) == 0);
    REQUIRE(f.list.descriptionRead(DEVICE_OBJECT, Pid::HardwareType, 0, f.description));
    CHECK(f.description.access == ACCESS_3_1);
    CHECK(f.description.type == (WRITE_ENABLE | static_cast<uint8_t>(Pdt::Generic06)));
}

// KNX 06 Profiles v02.01.01 A.2.3 (p. 138): PID_PORT_CONFIGURATION is "(3/3)" for 07B0h, optional and, if implemented,
// writable with the write level 3 (Table 3, p. 134: read only is not allowed); a PDT_UNSIGNED_CHAR (03_07_03 4)
TEST_CASE("SystemBProperties device object: the port configuration is writable", "[systemb][properties]")
{
    CoreFixture f;
    const uint8_t portConfiguration[1] = {0x5A};

    REQUIRE(f.list.valueWrite(DEVICE_OBJECT, Pid::PortConfiguration, 1, 1, portConfiguration,
                              sizeof(portConfiguration), f.response));
    CHECK(f.response.length == sizeof(portConfiguration));
    CHECK(f.value[0] == portConfiguration[0]);
    uint8_t stored = 0;
    REQUIRE(f.store.read(START + PORT_CONFIGURATION_OFFSET, &stored, sizeof(stored)));
    CHECK(stored == portConfiguration[0]);
    REQUIRE(f.list.descriptionRead(DEVICE_OBJECT, Pid::PortConfiguration, 0, f.description));
    CHECK(f.description.access == ACCESS_3_3);
    CHECK(f.description.type == (WRITE_ENABLE | static_cast<uint8_t>(Pdt::UnsignedChar)));
}

// KNX 03_03_07 3.4.4.2: an A_PropertyValue_Write with nr_of_elem 0 has no value; PID_DEVICE_CONTROL (06 Profiles
// A.2.3, 3/3, KNX 03_05_01 4.2.14) keeps its value, the response holds no octets
TEST_CASE("SystemBProperties device object: a write of 0 elements keeps the device control", "[systemb][properties]")
{
    CoreFixture f;
    constexpr uint8_t DEVICE_CONTROL = 0x04; // bit 2 (KNX 03_05_01 4.2.14)
    constexpr uint8_t LEFT_OVER = 0xFF;      // an octet behind the request, e.g. the checksum
    f.host.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] = DEVICE_CONTROL;
    const uint8_t data[1] = {LEFT_OVER};

    REQUIRE(f.list.valueWrite(DEVICE_OBJECT, Pid::DeviceControl, 0, 1, data, 0, f.response));
    CHECK(f.host.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] == DEVICE_CONTROL);
    CHECK(f.response.length == 0);
}

// KNX 03_05_01 4.2.5 and 4.23.2.3.3 Table 94: Start Loading takes Unloaded to Loading, the response holds the stored
// state; 06 Profiles A.2.4: PID_LOAD_STATE_CONTROL is 3/(3), PID_TABLE_REFERENCE 3/x, a PDT_UNSIGNED_LONG with the
// upper bits 0 (03_05_01 4.2.7)
TEST_CASE("SystemBProperties address table: load state control and table reference", "[systemb][properties]")
{
    CoreFixture f;
    uint8_t loadControl[LOAD_CONTROL_LENGTH] = {LOAD_EVENT_START};

    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, loadControl, LOAD_CONTROL_LENGTH,
                              f.response));
    CHECK(f.host.loadStates[ADDRESS_TABLE] == LOADING);
    CHECK(f.response.length == 1);
    CHECK(f.value[0] == LOADING);
    REQUIRE(f.list.descriptionRead(ADDRESS_TABLE, Pid::LoadStateControl, 0, f.description));
    CHECK(f.description.access == ACCESS_3_3);
    CHECK(f.description.type == (WRITE_ENABLE | static_cast<uint8_t>(Pdt::Control)));

    REQUIRE(f.store.setTableAddr(ADDRESS_TABLE_IDX, 0x1234));
    REQUIRE(f.list.valueRead(ADDRESS_TABLE, Pid::TableReference, 1, 1, f.response));
    CHECK(f.response.length == 4);
    CHECK(f.value[0] == 0x00);
    CHECK(f.value[1] == 0x00);
    CHECK(f.value[2] == 0x12);
    CHECK(f.value[3] == 0x34);
    REQUIRE(f.list.descriptionRead(ADDRESS_TABLE, Pid::TableReference, 0, f.description));
    CHECK(f.description.access == ACCESS_3_X);
}

// KNX 06 Profiles A.2.5: PID_TABLE is 3/(3), read only here; PDT_GENERIC_04, the format 1 of the table (03_05_01
// 4.17.5.2.5 Table 82). Element 0 is the number of entries of the loaded table (03_03_07 3.4.4.1), the maximum is
// fixed by the allocation range behind the length field
TEST_CASE("SystemBProperties association table: PID_TABLE", "[systemb][properties]")
{
    CoreFixture f;
    f.host.loadStates[ASSOCIATION_TABLE] = LOADED;
    REQUIRE(f.store.setTableAddr(ASSOCIATION_TABLE_IDX, ALLOCATION_START));
    REQUIRE(f.store.setAllocationSize(ASSOCIATION_TABLE_IDX, sizeof(f.host.associationTable)));

    REQUIRE(f.list.descriptionRead(ASSOCIATION_TABLE, Pid::Table, 0, f.description));
    CHECK(f.description.type == static_cast<uint8_t>(Pdt::Generic04));
    CHECK(f.description.access == ACCESS_3_X);
    CHECK(f.description.maxElements == (ALLOCATION_END - ALLOCATION_START - TABLE_LENGTH_SIZE) / ASSOCIATION_SIZE);

    REQUIRE(f.list.valueRead(ASSOCIATION_TABLE, Pid::Table, 1, 0, f.response));
    CHECK(f.value[0] == 0);
    CHECK(f.value[1] == 2);

    REQUIRE(f.list.valueRead(ASSOCIATION_TABLE, Pid::Table, 1, 2, f.response));
    CHECK(f.response.length == ASSOCIATION_SIZE);
    CHECK(memcmp(f.value, f.host.associationTable + TABLE_LENGTH_SIZE + ASSOCIATION_SIZE, ASSOCIATION_SIZE) == 0);
    CHECK_FALSE(f.list.valueRead(ASSOCIATION_TABLE, Pid::Table, 1, 3, f.response)); // behind the last entry
}

// KNX 03_05_01 4.2.28: PID_ERROR_CODE is a PDT_ENUM8 of DPT_ErrorClass_System (03_07_02 20.011); 06 Profiles A.2.8:
// (3/x)
TEST_CASE("SystemBProperties group object table: error code", "[systemb][properties]")
{
    CoreFixture f;
    constexpr uint8_t INSUFFICIENT_NON_VOLATILE_MEMORY = 6; // KNX 03_07_02 20.011
    REQUIRE(f.store.setErrorCode(GROUP_OBJECT_TABLE_IDX, INSUFFICIENT_NON_VOLATILE_MEMORY));

    REQUIRE(f.list.valueRead(GROUP_OBJECT_TABLE, Pid::ErrorCode, 1, 1, f.response));
    CHECK(f.response.length == 1);
    CHECK(f.value[0] == INSUFFICIENT_NON_VOLATILE_MEMORY);
    REQUIRE(f.list.descriptionRead(GROUP_OBJECT_TABLE, Pid::ErrorCode, 0, f.description));
    CHECK(f.description.type == static_cast<uint8_t>(Pdt::Enum8));
    CHECK(f.description.access == ACCESS_3_X);
    uint8_t value[1] = {0};
    CHECK_FALSE(f.list.valueWrite(GROUP_OBJECT_TABLE, Pid::ErrorCode, 1, 1, value, sizeof(value), f.response));
}

// KNX 06 Profiles A.2.6: PID_PROGRAM_VERSION is 3/3, PDT_GENERIC_05 (03_05_01 4.2.6); PID_MCB_TABLE (3/3) is written in
// Loading only (03_05_01 4.2.27), the application program 1 has 3 elements of 8 octets (Table 12)
TEST_CASE("SystemBProperties application program 1: program version and MCB", "[systemb][properties]")
{
    CoreFixture f;
    const uint8_t version[5] = {0x00, 0x4C, 0x12, 0x34, 0x56};

    REQUIRE(f.list.valueWrite(APPLICATION_PROGRAM_1, Pid::ProgramVersion, 1, 1, version, sizeof(version),
                              f.response));
    CHECK(f.response.length == sizeof(version));
    CHECK(memcmp(f.value, version, sizeof(version)) == 0);
    uint8_t stored[5] = {};
    REQUIRE(f.store.read(START + PROGRAM1_VERSION_OFFSET, stored, sizeof(stored)));
    CHECK(memcmp(stored, version, sizeof(stored)) == 0);
    REQUIRE(f.list.descriptionRead(APPLICATION_PROGRAM_1, Pid::ProgramVersion, 0, f.description));
    CHECK(f.description.access == ACCESS_3_3);

    const uint8_t mcb[MCB_ELEMENT_SIZE] = {0x00, 0x00, 0x00, 0x10, 0x00, 0x33, 0x00, 0x00};
    CHECK_FALSE(f.list.valueWrite(APPLICATION_PROGRAM_1, Pid::McbTable, 1, 2, mcb, sizeof(mcb), f.response));
    f.host.loadStates[APPLICATION_PROGRAM_1] = LOADING;
    REQUIRE(f.list.valueWrite(APPLICATION_PROGRAM_1, Pid::McbTable, 1, 2, mcb, sizeof(mcb), f.response));
    CHECK(f.store.mcbSize(APPLICATION_PROGRAM_1_IDX, 2) == 0x10);
    REQUIRE(f.list.descriptionRead(APPLICATION_PROGRAM_1, Pid::McbTable, 0, f.description));
    CHECK(f.description.maxElements == PROGRAM_1_MCB_ELEMENTS);
}

// KNX 03_05_01 v01.10.01 4.2.27.1.2 (p. 39, 40): on the transition from Loading to Loaded the device calculates the
// CRC16-CCITT of the segment into its MCB element. The example of the spec: "123456789" has the CRC E5CCh; this needs
// the start value 1D0Fh, the parameters of the spec name FFFFh (that would give 29B1h).
TEST_CASE("SystemBProperties address table: the CRC of the MCB matches the example of the spec",
          "[systemb][properties]")
{
    CoreFixture f;
    constexpr uint16_t CRC_OF_THE_EXAMPLE = 0xE5CC;
    const uint8_t example[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};

    uint8_t loadControl[LOAD_CONTROL_LENGTH] = {LOAD_EVENT_START};
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, loadControl, LOAD_CONTROL_LENGTH,
                              f.response));
    uint8_t allocation[LOAD_CONTROL_LENGTH] = {LOAD_EVENT_ADDITIONAL, SEGMENT_DATA_RELATIVE_ALLOCATION};
    allocation[ALLOCATION_SIZE_LOW_INDEX] = sizeof(example);
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, allocation, LOAD_CONTROL_LENGTH,
                              f.response));
    REQUIRE(f.value[0] == LOADING);
    REQUIRE(f.store.write(f.store.tableAddr(ADDRESS_TABLE_IDX), example, sizeof(example)));
    const uint8_t completed[LOAD_CONTROL_LENGTH] = {LOAD_EVENT_COMPLETED};
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, completed, LOAD_CONTROL_LENGTH,
                              f.response));
    REQUIRE(f.value[0] == LOADED);

    REQUIRE(f.list.valueRead(ADDRESS_TABLE, Pid::McbTable, 1, 1, f.response));
    REQUIRE(f.response.length == MCB_ELEMENT_SIZE);
    const auto crc =
            static_cast<uint16_t>((f.value[MCB_CRC_HIGH_INDEX] << BITS_PER_OCTET) | f.value[MCB_CRC_LOW_INDEX]);
    CHECK(crc == CRC_OF_THE_EXAMPLE);
}

// KNX 03_05_01 v01.10.01 4.2.27.1.2 (p. 39): the device calculates the CRC on the transition from Loading to Loaded.
// No Operation and Load Completed in Loaded are no transition (Table 94), so after a write of the memory in Loaded the
// MCB keeps the CRC of the loaded content and shows the change.
TEST_CASE("SystemBProperties address table: a write in Loaded and No Operation keep the CRC", "[systemb][properties]")
{
    CoreFixture f;
    constexpr uint16_t CRC_OF_THE_EXAMPLE = 0xE5CC; // "123456789", see the test of the CRC above
    const uint8_t example[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    const uint8_t start[LOAD_CONTROL_LENGTH] = {LOAD_EVENT_START};
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, start, LOAD_CONTROL_LENGTH, f.response));
    uint8_t allocation[LOAD_CONTROL_LENGTH] = {LOAD_EVENT_ADDITIONAL, SEGMENT_DATA_RELATIVE_ALLOCATION};
    allocation[ALLOCATION_SIZE_LOW_INDEX] = sizeof(example);
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, allocation, LOAD_CONTROL_LENGTH,
                              f.response));
    const uint32_t segment = f.store.tableAddr(ADDRESS_TABLE_IDX);
    REQUIRE(f.store.write(segment, example, sizeof(example)));
    const uint8_t completed[LOAD_CONTROL_LENGTH] = {LOAD_EVENT_COMPLETED};
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, completed, LOAD_CONTROL_LENGTH,
                              f.response));
    REQUIRE(f.value[0] == LOADED);

    const uint8_t changed = '0';
    REQUIRE(f.store.write(segment, &changed, sizeof(changed)));
    const uint8_t noOperation[LOAD_CONTROL_LENGTH] = {};
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, noOperation, LOAD_CONTROL_LENGTH,
                              f.response));
    REQUIRE(f.value[0] == LOADED);
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, completed, LOAD_CONTROL_LENGTH,
                              f.response));
    REQUIRE(f.value[0] == LOADED);

    REQUIRE(f.list.valueRead(ADDRESS_TABLE, Pid::McbTable, 1, 1, f.response));
    REQUIRE(f.response.length == MCB_ELEMENT_SIZE);
    const auto crc =
            static_cast<uint16_t>((f.value[MCB_CRC_HIGH_INDEX] << BITS_PER_OCTET) | f.value[MCB_CRC_LOW_INDEX]);
    CHECK(crc == CRC_OF_THE_EXAMPLE);
}

// KNX 03_05_01 v01.10.01 4.23.2.3.2 (p. 294): unknown events shall be ignored. The load event is the whole first octet
// of the Load Control (Table 93, 03_05_02 v02.01.02 3.31.3), 13h is none of the events, also if its lower nibble is
// the Additional Load Controls (03h) that would take Loaded to Error (Table 94).
TEST_CASE("SystemBProperties address table: an unknown load event is ignored", "[systemb][properties]")
{
    CoreFixture f;
    constexpr uint8_t UNKNOWN_LOAD_EVENT = 0x13;
    f.host.loadStates[ADDRESS_TABLE] = LOADED;
    const uint8_t unknown[LOAD_CONTROL_LENGTH] = {UNKNOWN_LOAD_EVENT};

    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, unknown, LOAD_CONTROL_LENGTH, f.response));
    CHECK(f.value[0] == LOADED);
    CHECK(f.host.loadStates[ADDRESS_TABLE] == LOADED);
}

// KNX 03_05_02 v02.01.02 3.31.3.4 (p. 141, 142): bit 0 of the mode of the Data Relative Allocation fills the allocated
// memory with the fill octet, the bits 1 to 7 are reserved; the mode 02h keeps the memory, the mode 01h fills it. A
// second allocation in Loading allocates the segment again at its base (03_05_03 v02.01.01 3.5.1.2 p. 40).
TEST_CASE("SystemBProperties address table: only bit 0 of the allocation mode fills the memory",
          "[systemb][properties]")
{
    CoreFixture f;
    constexpr uint8_t SEGMENT_SIZE = 4;
    constexpr uint8_t MODE_RESERVED_BIT_1 = 0x02;
    constexpr uint8_t MODE_FILL = 0x01;
    constexpr uint8_t FILL_OCTET = 0xFF;
    const uint8_t start[LOAD_CONTROL_LENGTH] = {LOAD_EVENT_START};
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, start, LOAD_CONTROL_LENGTH, f.response));
    uint8_t allocation[LOAD_CONTROL_LENGTH] = {LOAD_EVENT_ADDITIONAL, SEGMENT_DATA_RELATIVE_ALLOCATION};
    allocation[ALLOCATION_SIZE_LOW_INDEX] = SEGMENT_SIZE;
    allocation[ALLOCATION_FILL_INDEX] = FILL_OCTET;
    uint8_t segment[SEGMENT_SIZE] = {};
    const uint8_t untouched[SEGMENT_SIZE] = {};
    const uint8_t filled[SEGMENT_SIZE] = {FILL_OCTET, FILL_OCTET, FILL_OCTET, FILL_OCTET};

    allocation[ALLOCATION_MODE_INDEX] = MODE_RESERVED_BIT_1;
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, allocation, LOAD_CONTROL_LENGTH,
                              f.response));
    REQUIRE(f.value[0] == LOADING);
    REQUIRE(f.store.read(f.store.tableAddr(ADDRESS_TABLE_IDX), segment, sizeof(segment)));
    CHECK(memcmp(segment, untouched, sizeof(segment)) == 0);

    allocation[ALLOCATION_MODE_INDEX] = MODE_FILL;
    REQUIRE(f.list.valueWrite(ADDRESS_TABLE, Pid::LoadStateControl, 1, 1, allocation, LOAD_CONTROL_LENGTH,
                              f.response));
    REQUIRE(f.value[0] == LOADING);
    REQUIRE(f.store.read(f.store.tableAddr(ADDRESS_TABLE_IDX), segment, sizeof(segment)));
    CHECK(memcmp(segment, filled, sizeof(segment)) == 0);
}

// KNX 06 Profiles A.2.7: PID_RUN_STATE_CONTROL of the application program 2 is 3/(3), the minimum implementation of
// 03_05_01 4.24.2.1: read only, Running in Loaded and Halted otherwise (4.24.2.3.4, Table 95)
TEST_CASE("SystemBProperties application program 2: run state", "[systemb][properties]")
{
    CoreFixture f;
    f.host.loadStates[APPLICATION_PROGRAM_2] = LOADED;

    REQUIRE(f.list.valueRead(APPLICATION_PROGRAM_2, Pid::RunStateControl, 1, 1, f.response));
    CHECK(f.value[0] == RUNNING);
    f.host.loadStates[APPLICATION_PROGRAM_2] = UNLOADED;
    REQUIRE(f.list.valueRead(APPLICATION_PROGRAM_2, Pid::RunStateControl, 1, 1, f.response));
    CHECK(f.value[0] == 0);
    REQUIRE(f.list.descriptionRead(APPLICATION_PROGRAM_2, Pid::RunStateControl, 0, f.description));
    CHECK(f.description.access == ACCESS_3_X);
    const uint8_t event[1] = {RUN_EVENT_RESTART};
    CHECK_FALSE(f.list.valueWrite(APPLICATION_PROGRAM_2, Pid::RunStateControl, 1, 1, event, sizeof(event),
                                  f.response));
    CHECK(f.host.restarts == 0);
}

// KNX 03_05_01 4.24.2.3.2 Table 96: the run state event is the first octet of the value of the request; Restart
// restarts a loaded application (like A_Restart), Stop terminates it (Figure 65 note c); the response holds the run
// state read back (03_03_07 3.4.4.2)
TEST_CASE("SystemBProperties application program 1: run state events from the request", "[systemb][properties]")
{
    CoreFixture f;
    f.host.loadStates[APPLICATION_PROGRAM_1] = LOADED;
    f.host.ram[static_cast<uint8_t>(SystemBRamValue::RunState)] = RUNNING;

    const uint8_t stop[1] = {RUN_EVENT_STOP};
    REQUIRE(f.list.valueWrite(APPLICATION_PROGRAM_1, Pid::RunStateControl, 1, 1, stop, sizeof(stop), f.response));
    CHECK(f.value[0] == TERMINATED);
    CHECK(f.host.restarts == 0);

    const uint8_t restart[1] = {RUN_EVENT_RESTART};
    REQUIRE(f.list.valueWrite(APPLICATION_PROGRAM_1, Pid::RunStateControl, 1, 1, restart, sizeof(restart),
                              f.response));
    CHECK(f.value[0] == RUNNING);
    CHECK(f.host.restarts == 1);
    CHECK(f.host.restartType == RestartType::Basic);

    CHECK_FALSE(f.list.valueWrite(APPLICATION_PROGRAM_1, Pid::RunStateControl, 1, 1, restart, 0, f.response));
    CHECK(f.host.restarts == 1);
}

// KNX 03_03_07 3.4.4.1 and 3.4.3.2: an object or a property that is not there is answered without elements
TEST_CASE("SystemBProperties rejects an unknown object or property", "[systemb][properties]")
{
    CoreFixture f;

    CHECK_FALSE(f.list.valueRead(USER_OBJECT, Pid::ObjectType, 1, 1, f.response));
    CHECK_FALSE(f.list.valueRead(ADDRESS_TABLE, Pid::SerialNumber, 1, 1, f.response));
    CHECK_FALSE(f.list.descriptionRead(USER_OBJECT, Pid::None, 0, f.description));
    CHECK_FALSE(f.list.descriptionRead(DEVICE_OBJECT, Pid::TableReference, 0, f.description));
}

namespace
{
    constexpr uint8_t PID_OF_THE_USER = 0x40; //!< an object specific property identifier (KNX 03_07_03 4.3)

    constexpr PropertyEntry USER_PROPERTIES[] =
    {
        {Pid::ObjectType, Pdt::UnsignedInt, ACCESS_3_X, 0, 0},
        {static_cast<Pid>(PID_OF_THE_USER), Pdt::UnsignedChar, ACCESS_3_3, PropertyEntry::WRITABLE_Msk, 0},
    };

    /** Handler of an object the user appends: one octet in RAM */
    class UserHandler final : public PropertyHandler
    {
    public:
        bool read(uint8_t /* objectIdx */, const PropertyEntry& /* property */, uint8_t /* count */,
                  uint16_t /* start */, PropertyResponse& response) override
        {
            response.data[0] = octet;
            response.length = 1;
            return true;
        }

        bool write(uint8_t /* objectIdx */, const PropertyEntry& /* property */, uint8_t /* count */,
                   uint16_t /* start */, const uint8_t* data, int /* dataLength */, PropertyResponse& response) override
        {
            octet = data[0];
            response.data[0] = octet;
            response.length = 1;
            return true;
        }

        uint8_t octet = 0;
    };
} // namespace

// KNX 03_05_01 4.2.1: PID_OBJECT_TYPE of the appended object is its type, here the KNXnet/IP parameter object (11,
// 03_07_03 2.2); its other properties go to its own handler
TEST_CASE("SystemBProperties with an appended user object", "[systemb][properties]")
{
    CoreFixture f;
    UserHandler userHandler;
    PropertyObject objects[SystemBProperties::OBJECT_COUNT + 1] = {};
    for (uint8_t objectIdx = 0; objectIdx < SystemBProperties::OBJECT_COUNT; objectIdx++)
    {
        objects[objectIdx] = f.properties.objects()[objectIdx];
    }
    objects[USER_OBJECT] = {InterfaceObjectType::KnxnetIpParameter, USER_PROPERTIES, 2, &userHandler};
    const PropertyObjectList list(objects, SystemBProperties::OBJECT_COUNT + 1);

    REQUIRE(list.valueRead(USER_OBJECT, Pid::ObjectType, 1, 1, f.response));
    CHECK(f.value[1] == static_cast<uint8_t>(InterfaceObjectType::KnxnetIpParameter));

    const uint8_t data[1] = {0x5A};
    REQUIRE(list.valueWrite(USER_OBJECT, static_cast<Pid>(PID_OF_THE_USER), 1, 1, data, sizeof(data), f.response));
    CHECK(userHandler.octet == 0x5A);
    f.value[0] = 0;
    REQUIRE(list.valueRead(USER_OBJECT, static_cast<Pid>(PID_OF_THE_USER), 1, 1, f.response));
    CHECK(f.value[0] == 0x5A);

    REQUIRE(list.valueRead(DEVICE_OBJECT, Pid::ObjectType, 1, 1, f.response)); // the objects of the core stay
    CHECK(f.value[1] == static_cast<uint8_t>(InterfaceObjectType::Device));
}
