/*
 * Characterization tests of the property services of a MASK0705
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * Holds the current behavior of A_PropertyValue_Read/Write in the real handler: the properties of the device, address
 * table, association table and application object, PDT_UNSIGNED_INT (reversed) against PDT_GENERIC_xx (copied), the
 * load state control, the table references, run state, device control and PEI type, and the device descriptor with
 * mask version 0x0705. The tests document the current behavior, even where it looks wrong.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "mask0705_fixture.h"

#include <sblib/eib/apci.h>

using F = Mask0705Fixture;
using Data = std::vector<uint8_t>;

namespace
{
struct PropertyCase
{
    uint8_t objectIdx;
    PropertyID id;
    uint32_t address; //!< virtual address of the property value
    Data memory;      //!< bytes in memory
    Data onTheWire;   //!< the same value in a A_PropertyValue_Response
};

const std::vector<PropertyCase> propertyCases = {
    // PDT_UNSIGNED_INT is reversed, memory is little endian and the telegram big endian
    {OT_DEVICE, PID_SERVICE_CONTROL, F::FIELDS_BASE + 0x386, {0x34, 0x12}, {0x12, 0x34}},
    {OT_ADDR_TABLE, PID_TABLE_REFERENCE, F::ADDR_TAB_ADDR, {0x00, 0x40}, {0x40, 0x00}},
    {OT_ASSOC_TABLE, PID_TABLE_REFERENCE, F::ASSOC_TAB_ADDR, {0x10, 0x40}, {0x40, 0x10}},
    {OT_APPLICATION, PID_TABLE_REFERENCE, F::COMMS_TAB_ADDR, {0x20, 0x40}, {0x40, 0x20}},
    // PDT_GENERIC_xx is copied byte by byte
    {OT_DEVICE, PID_HARDWARE_TYPE, F::FIELDS_BASE + 0x390, {1, 2, 3, 4, 5, 6}, {1, 2, 3, 4, 5, 6}},
    {OT_ADDR_TABLE, PID_MCB_TABLE, F::FIELDS_BASE + 0x3A4, {1, 2, 3, 4, 5, 6, 7, 8}, {1, 2, 3, 4, 5, 6, 7, 8}},
    {OT_ASSOC_TABLE, PID_MCB_TABLE, F::FIELDS_BASE + 0x3AC, {1, 2, 3, 4, 5, 6, 7, 8}, {1, 2, 3, 4, 5, 6, 7, 8}},
    {OT_APPLICATION, PID_MCB_TABLE, F::FIELDS_BASE + 0x3B4, {1, 2, 3, 4, 5, 6, 7, 8}, {1, 2, 3, 4, 5, 6, 7, 8}},
};

/** Payload of a DMP_LoadStateMachineWrite_RCo_IO */
Data loadControlIo(const uint8_t control)
{
    Data data(DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_LENGTH, 0);
    data[0] = control;
    return data;
}
}

TEST_CASE("MASK0705 properties and memory access the same bytes", "[poc][properties][mask0705]")
{
    SECTION("memory write -> property read")
    {
        for (const auto& [objectIdx, id, address, memory, onTheWire] : propertyCases)
        {
            F f;
            f.memoryWrite(address, memory);
            const auto result = f.propertyRead(objectIdx, id);
            INFO("object " << static_cast<int>(objectIdx) << " property " << static_cast<int>(id));
            REQUIRE(result.count == 1);
            REQUIRE(result.data == onTheWire);
        }
    }

    SECTION("property write -> memory read")
    {
        for (const auto& [objectIdx, id, address, memory, onTheWire] : propertyCases)
        {
            if (id == PID_TABLE_REFERENCE)
            {
                continue; // not writable
            }

            F f;
            f.bcu->userEeprom->modified(false);
            f.propertyWrite(objectIdx, id, onTheWire);
            INFO("object " << static_cast<int>(objectIdx) << " property " << static_cast<int>(id));
            REQUIRE(f.bcu->userEeprom->isModified());
            REQUIRE(f.memoryRead(address, static_cast<uint8_t>(memory.size())).data == memory);
        }
    }

    SECTION("PDT_GENERIC_xx: property write followed by property read returns the value")
    {
        F f;
        const Data value = {1, 2, 3, 4, 5, 6};
        REQUIRE(f.propertyWrite(OT_DEVICE, PID_HARDWARE_TYPE, value).data == value);
        REQUIRE(f.propertyRead(OT_DEVICE, PID_HARDWARE_TYPE).data == value);
    }

    SECTION("PDT_UNSIGNED_INT: property write followed by property read returns the value")
    {
        F f;
        const Data value = {0x12, 0x34};
        REQUIRE(f.propertyWrite(OT_DEVICE, PID_SERVICE_CONTROL, value).data == value);
        REQUIRE(f.propertyRead(OT_DEVICE, PID_SERVICE_CONTROL).data == value);
    }
}

TEST_CASE("MASK0705 table references after a download", "[poc][properties][mask0705]")
{
    F f;
    f.downloadTables();

    SECTION("PID_TABLE_REFERENCE is big endian on the wire")
    {
        REQUIRE(f.propertyRead(OT_ADDR_TABLE, PID_TABLE_REFERENCE).data ==
                Data {HIGH_BYTE(F::ADDR_TABLE), lowByte(F::ADDR_TABLE)});
        REQUIRE(f.propertyRead(OT_ASSOC_TABLE, PID_TABLE_REFERENCE).data ==
                Data {HIGH_BYTE(F::ASSOC_TABLE), lowByte(F::ASSOC_TABLE)});
        REQUIRE(f.propertyRead(OT_APPLICATION, PID_TABLE_REFERENCE).data ==
                Data {HIGH_BYTE(F::COM_TABLE), lowByte(F::COM_TABLE)});
    }

    SECTION("PID_LOAD_STATE_CONTROL of the three tables reads loaded")
    {
        for (const uint8_t objectIdx : {OT_ADDR_TABLE, OT_ASSOC_TABLE, OT_APPLICATION})
        {
            REQUIRE(f.propertyRead(objectIdx, PID_LOAD_STATE_CONTROL).data == Data {LS_LOADED});
        }
        REQUIRE(f.propertyRead(OT_DEVICE, PID_LOAD_STATE_CONTROL).data == Data {LS_UNLOADED});
    }

    SECTION("the interface object type of each object")
    {
        REQUIRE(f.propertyRead(OT_DEVICE, PID_OBJECT_TYPE).data == Data {0x00, OT_DEVICE});
        REQUIRE(f.propertyRead(OT_ADDR_TABLE, PID_OBJECT_TYPE).data == Data {0x00, OT_ADDR_TABLE});
        REQUIRE(f.propertyRead(OT_ASSOC_TABLE, PID_OBJECT_TYPE).data == Data {0x00, OT_ASSOC_TABLE});
        REQUIRE(f.propertyRead(OT_APPLICATION, PID_OBJECT_TYPE).data == Data {0x00, OT_APPLICATION});
    }
}

TEST_CASE("MASK0705 load state control by property", "[poc][properties][mask0705]")
{
    F f;

    SECTION("a load control answers with the new load state and sets the load state byte")
    {
        const auto result = f.propertyWrite(OT_ADDR_TABLE, PID_LOAD_STATE_CONTROL, loadControlIo(LC_START_LOADING));
        REQUIRE(result.data == Data {LS_LOADING});
        REQUIRE(f.memoryRead(F::LOAD_STATE + OT_ADDR_TABLE, 1).data == Data {LS_LOADING});
        REQUIRE(f.propertyRead(OT_ADDR_TABLE, PID_LOAD_STATE_CONTROL).data == Data {LS_LOADING});
    }

    SECTION("load controls by property walk the load state through loaded and unloaded")
    {
        f.propertyWrite(OT_ADDR_TABLE, PID_LOAD_STATE_CONTROL, loadControlIo(LC_START_LOADING));
        f.propertyWrite(OT_ADDR_TABLE, PID_LOAD_STATE_CONTROL, loadControlIo(LC_LOAD_COMPLETED));
        REQUIRE(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
        f.propertyWrite(OT_ADDR_TABLE, PID_LOAD_STATE_CONTROL, loadControlIo(LC_UNLOAD));
        REQUIRE(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED);
    }
}

TEST_CASE("MASK0705 run state, device control and PEI type by property", "[poc][properties][mask0705]")
{
    F f;

    SECTION("run state reads Halted without a loaded application, Running with one")
    {
        REQUIRE(f.propertyRead(OT_APPLICATION, PID_RUN_STATE_CONTROL).data == Data {0});
        f.downloadTables();
        REQUIRE(f.propertyRead(OT_APPLICATION, PID_RUN_STATE_CONTROL).data == Data {1});
    }

    SECTION("run state cannot be written by property")
    {
        f.downloadTables();
        REQUIRE(f.propertyWrite(OT_APPLICATION, PID_RUN_STATE_CONTROL, {0}).count == 0);
        REQUIRE(f.propertyRead(OT_APPLICATION, PID_RUN_STATE_CONTROL).data == Data {1});
    }

    SECTION("device control and PEI type are not part of the user RAM")
    {
        f.memoryWrite(F::RAM_START + 0x62, {DEVCTRL_MEM_AUTO_RESPONSE, 0x14});
        REQUIRE(f.propertyRead(OT_DEVICE, PID_DEVICE_CONTROL).data == Data {0});
        REQUIRE(f.propertyRead(OT_DEVICE, PID_PEI_TYPE).data == Data {0});
    }

    SECTION("device control is writable by property and read back")
    {
        REQUIRE(f.propertyWrite(OT_DEVICE, PID_DEVICE_CONTROL, {DEVCTRL_MEM_AUTO_RESPONSE}).data ==
                Data {DEVCTRL_MEM_AUTO_RESPONSE});
        REQUIRE(f.bcu->userRam->deviceControl() == DEVCTRL_MEM_AUTO_RESPONSE);
        REQUIRE(f.propertyRead(OT_DEVICE, PID_DEVICE_CONTROL).data == Data {DEVCTRL_MEM_AUTO_RESPONSE});
    }

    SECTION("PEI type is read only")
    {
        REQUIRE(f.propertyWrite(OT_DEVICE, PID_PEI_TYPE, {0x14}).count == 0);
        REQUIRE(f.propertyRead(OT_DEVICE, PID_PEI_TYPE).data == Data {0});
    }
}

TEST_CASE("MASK0705 property errors", "[poc][properties][mask0705]")
{
    F f;
    f.bcu->userEeprom->modified(false);

    SECTION("read only property is refused and changes nothing")
    {
        const auto before = f.memoryRead(F::ADDR_TAB_ADDR, 2).data;
        REQUIRE(f.propertyWrite(OT_ADDR_TABLE, PID_TABLE_REFERENCE, {0x12, 0x34}).count == 0);
        REQUIRE(f.memoryRead(F::ADDR_TAB_ADDR, 2).data == before);
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
    }

    SECTION("unknown property and unknown object")
    {
        REQUIRE(f.propertyRead(OT_DEVICE, 0xFE).count == 0);
        REQUIRE(f.propertyRead(NUM_PROP_OBJECTS, PID_LOAD_STATE_CONTROL).count == 0);
    }

    SECTION("more than 10 bytes are refused")
    {
        REQUIRE(f.propertyRead(OT_DEVICE, PID_HARDWARE_TYPE, 2).count == 0);
    }
}

TEST_CASE("MASK0705 device descriptor", "[poc][properties][mask0705]")
{
    F f;
    uint8_t telegram[32] = {};
    uint8_t sendBuffer[32] = {};
    initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
    initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);

    SECTION("type 0 answers with the mask version 0x0705, the only difference to a MASK0701")
    {
        REQUIRE(f.bcu->getMaskVersion() == F::MASK_VERSION);
        REQUIRE(f.bcu->processApci(APCI_DEVICEDESCRIPTOR_READ_PDU, telegram, 8, sendBuffer));
        REQUIRE(apciCommand(sendBuffer) == APCI_DEVICEDESCRIPTOR_RESPONSE_PDU);
        const int tpci = telegramTpciIndex(sendBuffer);
        REQUIRE(makeWord(sendBuffer[tpci + 2], sendBuffer[tpci + 3]) == F::MASK_VERSION);
    }

    SECTION("a type other than 0 is not answered")
    {
        telegram[telegramTpciIndex(telegram) + 1] = 0x01;
        REQUIRE_FALSE(f.bcu->processApci(APCI_DEVICEDESCRIPTOR_READ_PDU, telegram, 8, sendBuffer));
    }
}
