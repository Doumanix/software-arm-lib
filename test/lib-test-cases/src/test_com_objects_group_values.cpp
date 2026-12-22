/**
 * Unit tests of group values of different sizes on the emulated line: A_GroupValue_Write, A_GroupValue_Read and
 * A_GroupValue_Response with values in standard and L_Data_Extended frames, the length check on receive and values
 * that do not fit into the telegram buffer. SYSTEM B has group objects of up to 252 octets, BCU1 the small ones. Every
 * case runs with each SBLIB_MAX_APDU_LENGTH and expects what fits into the telegram buffer. Only the public interface
 * of the BCU is used.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_bcu_line.h"
#include <sblib/eib/bcu1.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/types.h>
#include <sblib/timer.h>
#include <cstring>
#include <iterator>
#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using namespace bcu_line;

    // T_Data_Group, TPCI 00h (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6); A_GroupValue_Read, _Response and _Write
    // with a value of up to 6 bit in the APCI octet or the value in the octets after it (KNX 03_03_07 v02.01.01
    // 3.1.2 and 3.1.3, Figures 5 to 8, pp. 14-17)
    constexpr uint8_t T_DATA_GROUP = 0x00;
    constexpr uint8_t GROUP_VALUE_READ = 0x00;
    constexpr uint8_t GROUP_VALUE_RESPONSE = 0x40;
    constexpr uint8_t GROUP_VALUE_WRITE = 0x80;

    // Test values: a 1 bit value in the APCI octet, the first octet of a value pattern, 2 octet values and an octet
    // too many
    constexpr uint8_t BIT_ON = 1;
    constexpr uint8_t PATTERN_START = 0x30;
    constexpr uint16_t SENT_VALUE = 0x1234;
    constexpr uint16_t RECEIVED_VALUE = 0x5678;
    constexpr uint8_t EXTRA_OCTET = 0x9A;

    // A frame of the largest object takes about 350 ms on the line, longer than bcu_line::RESPONSE_TIME
    constexpr uint64_t LONG_RESPONSE_TIME = 500000;

    /** @return The TPDU of an A_GroupValue_Write or _Response with the value in the octets after the APCI */
    Frame groupValue(const uint8_t apci, const Frame& value)
    {
        Frame tpdu = {T_DATA_GROUP, apci};
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        return tpdu;
    }

    /** @return A frame of the remote device to a group address, standard or extended */
    Frame toGroup(const bool extended, const uint16_t group, const Frame& tpdu)
    {
        return frame(extended, true, REMOTE_ADDRESS, group, true, tpdu);
    }

    /** @return A frame of the BCU to a group address, extended if the APDU does not fit into a standard frame */
    Frame fromBcu(const uint16_t group, const Frame& tpdu)
    {
        return frame(tpdu.size() - 1 > LPDU_STANDARD_MAX_APDU_LENGTH, true, OWN_ADDRESS, group, true, tpdu);
    }

    /** @return A value of the given length, the octets count up from first */
    Frame pattern(const size_t length, const uint8_t first)
    {
        Frame value(length);
        for (size_t i = 0; i < length; ++i)
        {
            value[i] = static_cast<uint8_t>(first + i);
        }
        return value;
    }

    /** @return True if an APDU of this length fits into the telegram buffer, standard or extended frame */
    constexpr bool apduFits(const uint16_t apduLength)
    {
        return apduLength <= SBLIB_MAX_APDU_LENGTH;
    }

    /**
     * Run until the BCU has sent a frame and acknowledge it, like BcuOnLine::sentFrame(), but wait up to
     * @ref LONG_RESPONSE_TIME.
     *
     * @return The frame without the check octet, empty if the BCU sent nothing
     */
    template<class Device>
    Frame sentLongFrame(BcuOnLine<Device>& t)
    {
        const uint64_t end = t.line.now() + LONG_RESPONSE_TIME;
        std::vector<LineCharacter> sent;
        while (t.line.now() < end)
        {
            t.run(KnxTp1Line::TP1_BIT_TIME);
            sent = t.line.sentCharacters();
            if (!sent.empty() && (t.line.now() > sent.back().start + FRAME_END_TIME))
            {
                break;
            }
        }
        if (sent.empty())
        {
            return {};
        }

        t.line.acknowledge(SB_BUS_ACK);
        t.line.clearSentCharacters();

        Frame frame;
        uint8_t check = 0xff;
        for (const auto& character: sent)
        {
            frame.push_back(character.value);
            check ^= character.value;
        }
        if (check != 0)
        {
            return {0xff}; // a wrong check octet does not match any expected frame
        }
        frame.pop_back();
        return frame;
    }

    /** @return The numbers of all objects with the update flag set, the flags are cleared */
    template<class Device>
    std::vector<int> updatedObjects(BcuOnLine<Device>& t)
    {
        std::vector<int> objects;
        int objno = t.device.comObjects->nextUpdatedObject();
        while (objno != INVALID_OBJECT_NUMBER)
        {
            objects.push_back(objno);
            objno = t.device.comObjects->nextUpdatedObject();
        }
        return objects;
    }

    namespace system_b
    {
        // SYSTEM B tables (association table realisation type 6, KNX 03_05_01 4.11.4, as ComObjectsSYSTEMB and
        // AddrTablesSYSTEMB read them): the group address table with 2 octets number of addresses, then the
        // addresses; the association table with 2 octets number of entries, then group address index (1..) and
        // object number of 2 octets each. The object table (ComObjectsSYSTEMB::objectConfigTable()) has the number
        // of objects in octet 0, the pointer to the RAM flags in octets 1 and 2, and config and type of object n in
        // octets 2n and 2n + 1. The config of object 1 shares its octet with the RAM flags pointer, so object 1 is a
        // filler without association. The values lie in the user RAM from 05FEh on, in the order of the objects
        // (ComObjectsSYSTEMB::objectValuePtr()); the filler moves them behind the system octets of the RAM.
        constexpr uint16_t ADDR_TABLE = 0x3400;
        constexpr uint16_t ASSOC_TABLE = 0x3420;
        constexpr uint16_t COMMS_TABLE = 0x3440;
        constexpr uint16_t RAM_FLAGS = 0x0880;
        constexpr uint16_t RAM_VALUES = 0x05FE;

        // Object types and sizes (KNX 03_05_01 4.12.5.2.4.1.4 and 4.18.6, ComObjectsSYSTEMB::objectSize()):
        // type 14 has 14 octets, type n of 21..254 has n - 6 octets, type 255 has 252
        constexpr uint8_t TYPE_SIZE_OFFSET = 6; // type n of 21..254 has n - 6 octets
        constexpr uint8_t FILLER_SIZE = 210;
        constexpr uint8_t FILLER_TYPE = FILLER_SIZE + TYPE_SIZE_OFFSET;
        constexpr uint8_t TYPE_14 = 14;
        constexpr uint8_t TYPE_15 = 21;
        constexpr uint8_t TYPE_20 = 26;
        constexpr uint8_t TYPE_252 = 255;

        constexpr uint8_t READ_WRITE = COMCONF_COMM | COMCONF_READ | COMCONF_WRITE | COMCONF_PRIO_LOW;
        constexpr uint8_t WRITE_ONLY = COMCONF_COMM | COMCONF_WRITE | COMCONF_PRIO_LOW;

        struct Object
        {
            uint8_t config;
            uint8_t type;
            uint8_t size;
            uint8_t groupIndex; // index into Groups + 1, 0 for no association
        };

        constexpr uint16_t GROUPS[] = {0x0A01, 0x0A02, 0x0A03, 0x0A04, 0x0A05}; // 1/2/1 .. 1/2/5

        // Object 1 is the filler; 7 and 8 share the group address of 4 and are updated by the local path
        constexpr Object OBJECTS[] = {
                {COMCONF_UPDATE, FILLER_TYPE, FILLER_SIZE, 0}, // config octet = low octet of RAM_FLAGS
                {READ_WRITE, TYPE_14, 14, 1},
                {READ_WRITE, TYPE_15, 15, 2},
                {READ_WRITE, TYPE_20, 20, 3},
                {READ_WRITE, TYPE_252, 252, 4},
                {READ_WRITE, BIT_1, 1, 5},
                {WRITE_ONLY, TYPE_20, 20, 3},
                {WRITE_ONLY, TYPE_14, 14, 3},
        };
        constexpr int OBJECT_COUNT = static_cast<int>(std::size(OBJECTS));

        // The object table holds the RAM flags pointer in octets 1 and 2, octet 2 is also the config of object 1
        constexpr uint8_t COMMS_TABLE_RAM_FLAGS_LOW_OCTET = 2;

        constexpr int OBJECT_14 = 2;
        constexpr int OBJECT_15 = 3;
        constexpr int OBJECT_20 = 4;
        constexpr int OBJECT_252 = 5;
        constexpr int OBJECT_BIT = 6;
        constexpr int LOCAL_20 = 7;
        constexpr int LOCAL_14 = 8;

        static_assert(lowByte(RAM_FLAGS) == COMCONF_UPDATE, "the RAM flags pointer is the config of object 1");

        /** @return The group address of an object */
        uint16_t groupOf(const int objno)
        {
            return GROUPS[OBJECTS[objno - 1].groupIndex - 1];
        }

        /** @return Pointer to the value of an object in the user RAM, the octets in reverse order */
        uint8_t* valueOf(SYSTEMB& bcu, const int objno)
        {
            uint16_t address = RAM_VALUES;
            for (int i = 1; i < objno; ++i)
            {
                address += OBJECTS[i - 1].size;
            }
            return bcu.userMemoryPtr(address);
        }

        /** @return The value of an object as sent on the bus */
        Frame busValue(SYSTEMB& bcu, const int objno)
        {
            const uint8_t* value = valueOf(bcu, objno);
            const uint8_t size = OBJECTS[objno - 1].size;
            Frame octets;
            for (int i = size - 1; i >= 0; --i)
            {
                octets.push_back(value[i]);
            }
            return octets;
        }

        /** Set the value of an object to the value as sent on the bus */
        void setBusValue(SYSTEMB& bcu, const int objno, const Frame& octets)
        {
            uint8_t* value = valueOf(bcu, objno);
            for (size_t i = 0; i < octets.size(); ++i)
            {
                value[octets.size() - 1 - i] = octets[i];
            }
        }

        /** Append a value of 2 octets, high octet first */
        void appendWord(Frame& octets, const uint16_t value)
        {
            octets.push_back(static_cast<uint8_t>(HIGH_BYTE(value)));
            octets.push_back(static_cast<uint8_t>(lowByte(value)));
        }

        /** Copy a table into the user memory */
        void writeTable(SYSTEMB& bcu, const uint16_t address, const Frame& table)
        {
            memcpy(bcu.userMemoryPtr(address), table.data(), table.size());
        }

        void configure(SYSTEMB& bcu)
        {
            Frame addrTable;
            appendWord(addrTable, static_cast<uint16_t>(std::size(GROUPS)));
            for (const uint16_t group: GROUPS)
            {
                appendWord(addrTable, group);
            }
            bcu.userEeprom->addrTabAddr() = ADDR_TABLE;
            writeTable(bcu, ADDR_TABLE, addrTable);

            Frame associations;
            uint16_t entries = 0;
            for (int objno = 1; objno <= OBJECT_COUNT; ++objno)
            {
                if (OBJECTS[objno - 1].groupIndex == 0)
                {
                    continue;
                }
                appendWord(associations, OBJECTS[objno - 1].groupIndex);
                appendWord(associations, static_cast<uint16_t>(objno));
                ++entries;
            }
            Frame assocTable;
            appendWord(assocTable, entries);
            assocTable.insert(assocTable.end(), associations.begin(), associations.end());
            bcu.userEeprom->assocTabAddr() = ASSOC_TABLE;
            writeTable(bcu, ASSOC_TABLE, assocTable);

            Frame commsTable = {OBJECT_COUNT, HIGH_BYTE(RAM_FLAGS)};
            for (const Object& object: OBJECTS)
            {
                commsTable.push_back(object.config);
                commsTable.push_back(object.type);
            }
            bcu.userEeprom->commsTabAddr() = COMMS_TABLE;
            writeTable(bcu, COMMS_TABLE, commsTable);
            REQUIRE(commsTable.at(COMMS_TABLE_RAM_FLAGS_LOW_OCTET) == lowByte(RAM_FLAGS));

            for (int objno = 1; objno <= OBJECT_COUNT; ++objno)
            {
                setBusValue(bcu, objno, Frame(OBJECTS[objno - 1].size, 0));
            }
        }
    } // namespace system_b
} // namespace

TEST_CASE("ComObjects SYSTEM B: A_GroupValue_Read is answered in a standard or an extended frame",
          "[SBLIB][KNX][ComObjects][SYSTEMB]")
{
    using namespace system_b;
    const int objno = GENERATE(OBJECT_14, OBJECT_15, OBJECT_20, OBJECT_252);
    const uint8_t size = OBJECTS[objno - 1].size;
    INFO("object " << objno << ", " << static_cast<int>(size) << " octets");

    BcuOnLine<SYSTEMB> t;
    configure(t.device);
    const Frame value = pattern(size, 0x10);
    setBusValue(t.device, objno, value);

    REQUIRE(t.receive(toGroup(false, groupOf(objno), {T_DATA_GROUP, GROUP_VALUE_READ})));
    if (apduFits(size + 1))
    {
        REQUIRE(sentLongFrame(t) == fromBcu(groupOf(objno), groupValue(GROUP_VALUE_RESPONSE, value)));
    }
    else
    {
        REQUIRE(sentLongFrame(t).empty());
    }
    // The value is unchanged; the local objects of the same group address are checked in the next test case
    REQUIRE(busValue(t.device, objno) == value);
}

TEST_CASE("ComObjects SYSTEM B: a response that does not fit into the telegram buffer leaves the send buffer alone",
          "[SBLIB][KNX][ComObjects][SYSTEMB]")
{
    // The value is checked against the telegram buffer before the send buffer is taken: an APDU of the object size
    // + 1 that does not fit leaves the send buffer as it is, without looking at the line. 14 octets (APDU 15) fit into
    // every buffer, 15 octets (APDU 16) only into a buffer for extended frames. The send buffer is cleared through
    // the public interface of the transport layer before the request and released as after a sent frame.
    using namespace system_b;
    const int objno = GENERATE(OBJECT_14, OBJECT_15);
    const uint8_t size = OBJECTS[objno - 1].size;
    INFO("object " << objno << ", " << static_cast<int>(size) << " octets");

    BcuOnLine<SYSTEMB> t;
    configure(t.device);
    setBusValue(t.device, objno, pattern(size, 0x50));
    uint8_t* sendBuffer = t.device.acquireSendBuffer();
    memset(sendBuffer, 0, TelegramBufferSize);
    t.device.finishedSendingTelegram(true);

    REQUIRE(t.receive(toGroup(false, groupOf(objno), {T_DATA_GROUP, GROUP_VALUE_READ})));
    REQUIRE(sentLongFrame(t).empty() == !apduFits(size + 1));
    sendBuffer = t.device.acquireSendBuffer();
    REQUIRE((destinationAddress(sendBuffer) == groupOf(objno)) == apduFits(size + 1));
}

TEST_CASE("ComObjects SYSTEM B: the response updates the local objects of the same size only",
          "[SBLIB][KNX][ComObjects][SYSTEMB]")
{
    using namespace system_b;
    BcuOnLine<SYSTEMB> t;
    configure(t.device);
    const Frame value = pattern(20, 0x40);
    setBusValue(t.device, OBJECT_20, value);

    REQUIRE(t.receive(toGroup(false, groupOf(OBJECT_20), {T_DATA_GROUP, GROUP_VALUE_READ})));
    if (apduFits(21))
    {
        REQUIRE(sentLongFrame(t) == fromBcu(groupOf(OBJECT_20), groupValue(GROUP_VALUE_RESPONSE, value)));
        REQUIRE(busValue(t.device, LOCAL_20) == value);
        REQUIRE(updatedObjects(t) == std::vector<int>{LOCAL_20});
    }
    else
    {
        REQUIRE(sentLongFrame(t).empty());
        REQUIRE(busValue(t.device, LOCAL_20) == Frame(20, 0));
        REQUIRE(updatedObjects(t).empty());
    }
    REQUIRE(busValue(t.device, LOCAL_14) == Frame(14, 0));
}

TEST_CASE("ComObjects SYSTEM B: A_GroupValue_Write and _Response with a value of the object size",
          "[SBLIB][KNX][ComObjects][SYSTEMB]")
{
    using namespace system_b;
    const int objno = GENERATE(OBJECT_14, OBJECT_15, OBJECT_20, OBJECT_252);
    const bool extended = GENERATE(false, true);
    const uint8_t apci = GENERATE(GROUP_VALUE_WRITE, GROUP_VALUE_RESPONSE);
    const uint8_t size = OBJECTS[objno - 1].size;
    const uint16_t apduLength = size + 1;
    if (!extended && (apduLength > LPDU_STANDARD_MAX_APDU_LENGTH))
    {
        SUCCEED("a standard frame holds 15 octets of APDU");
        return;
    }
    INFO("object " << objno << ", " << static_cast<int>(size) << " octets, extended " << extended << ", APCI "
                   << static_cast<int>(apci));

    BcuOnLine<SYSTEMB> t;
    configure(t.device);
    const Frame value = pattern(size, 0x20);

    t.receive(toGroup(extended, groupOf(objno), groupValue(apci, value)));
    // A frame is received if it fits into the telegram buffer (frame format and APDU length)
    if ((!extended && apduFits(apduLength)) || (extended && extendedFrameFits(apduLength)))
    {
        REQUIRE(busValue(t.device, objno) == value);
        std::vector<int> expected = {objno};
        if (objno == OBJECT_20)
        {
            expected.push_back(LOCAL_20);
        }
        REQUIRE(updatedObjects(t) == expected);
    }
    else
    {
        REQUIRE(busValue(t.device, objno) == Frame(size, 0));
        REQUIRE(updatedObjects(t).empty());
    }
    REQUIRE(busValue(t.device, LOCAL_14) == Frame(14, 0));
    REQUIRE(t.sentFrame().empty());
}

TEST_CASE("ComObjects SYSTEM B: a value one octet shorter or longer than the object is discarded",
          "[SBLIB][KNX][ComObjects][SYSTEMB]")
{
    using namespace system_b;
    const int objno = GENERATE(OBJECT_14, OBJECT_15, OBJECT_20, OBJECT_252, OBJECT_BIT);
    const int delta = GENERATE(-1, 1);
    const bool extended = GENERATE(false, true);
    const uint8_t size = OBJECTS[objno - 1].size;
    uint16_t apduLength = size + 1;
    if (objno == OBJECT_BIT)
    {
        apduLength = 1;
    }
    apduLength = static_cast<uint16_t>(apduLength + delta);
    if (apduLength < 2)
    {
        SUCCEED("an A_GroupValue_Write has the APCI octet, the shorter value of a 1 bit object is not possible");
        return;
    }
    if (!extended && (apduLength > LPDU_STANDARD_MAX_APDU_LENGTH))
    {
        SUCCEED("a standard frame holds 15 octets of APDU");
        return;
    }
    if (apduLength > LPDU_EXTENDED_MAX_APDU_LENGTH)
    {
        SUCCEED("an extended frame holds 254 octets of APDU");
        return;
    }
    INFO("object " << objno << ", APDU length " << apduLength << ", extended " << extended);

    BcuOnLine<SYSTEMB> t;
    configure(t.device);
    t.receive(toGroup(extended, groupOf(objno), groupValue(GROUP_VALUE_WRITE, pattern(apduLength - 1, PATTERN_START))));
    REQUIRE(busValue(t.device, objno) == Frame(size, 0));
    REQUIRE(updatedObjects(t).empty());
    REQUIRE(t.sentFrame().empty());
}

TEST_CASE("ComObjects SYSTEM B: a value of up to 6 bit is in the APCI octet",
          "[SBLIB][KNX][ComObjects][SYSTEMB]")
{
    using namespace system_b;
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<SYSTEMB> t;
    configure(t.device);

    REQUIRE(t.receive(toGroup(extended, groupOf(OBJECT_BIT), {T_DATA_GROUP, GROUP_VALUE_WRITE | BIT_ON})));
    REQUIRE(busValue(t.device, OBJECT_BIT) == Frame{BIT_ON});
    REQUIRE(updatedObjects(t) == std::vector<int>{OBJECT_BIT});

    REQUIRE(t.receive(toGroup(false, groupOf(OBJECT_BIT), {T_DATA_GROUP, GROUP_VALUE_READ})));
    REQUIRE(t.sentFrame() == fromBcu(groupOf(OBJECT_BIT), {T_DATA_GROUP, GROUP_VALUE_RESPONSE | BIT_ON}));
}

namespace
{
    namespace bcu1
    {
        // BCU1 tables in the EEPROM, realisation type 1, as in test_com_objects_frame_formats.cpp: the group
        // addresses from 0119h on, the association table at 0100h + assocTabPtr, the object table at
        // 0100h + commsTabPtr with the RAM flags pointer and data pointer, config and type of each object
        // (ComObjectsBCU1::objectConfigBCU1())
        constexpr uint8_t ASSOC_TAB_PTR = 0x30;
        constexpr uint8_t COMMS_TAB_PTR = 0x40;
        constexpr uint16_t EEPROM_START = 0x0100;
        constexpr uint8_t RAM_FLAGS = 0x50;
        constexpr uint8_t RAM_VALUE_2 = 0x52;   // the 2 octets of object 0
        constexpr uint8_t RAM_VALUE_BIT = 0x54; // object 1
        constexpr uint8_t CONFIG = COMCONF_COMM | COMCONF_TRANS | COMCONF_WRITE | COMCONF_READ | COMCONF_PRIO_LOW;

        constexpr uint16_t GROUP_2 = 0x0A11;   // 1/2/17
        constexpr uint16_t GROUP_BIT = 0x0A12; // 1/2/18
        constexpr int OBJECT_2 = 0;
        constexpr int OBJECT_BIT = 1;

        void configure(BCU1& bcu)
        {
            bcu.userEeprom->addrTabSize() = 3; // the own address and 2 group addresses
            const uint8_t groupAddresses[] = {HIGH_BYTE(GROUP_2), lowByte(GROUP_2), HIGH_BYTE(GROUP_BIT),
                                              lowByte(GROUP_BIT)};
            memcpy(bcu.userEeprom->addrTab() + BCU1_GROUP_ADDRESSES_OFFSET, groupAddresses, sizeof(groupAddresses));

            bcu.userEeprom->assocTabPtr() = ASSOC_TAB_PTR;
            // 2 associations: group address index 1 with object 0, index 2 with object 1
            const uint8_t assocTable[] = {2, 1, OBJECT_2, 2, OBJECT_BIT};
            memcpy(bcu.userMemoryPtr(EEPROM_START + ASSOC_TAB_PTR), assocTable, sizeof(assocTable));

            bcu.userEeprom->commsTabPtr() = COMMS_TAB_PTR;
            // 2 objects: RAM flags table pointer, then data pointer, config and type of each object
            const uint8_t commsTable[] = {2, RAM_FLAGS, RAM_VALUE_2, CONFIG, BYTE_2, RAM_VALUE_BIT, CONFIG, BIT_1};
            memcpy(bcu.userMemoryPtr(EEPROM_START + COMMS_TAB_PTR), commsTable, sizeof(commsTable));

            // The BCU sends group telegrams only while the application runs (BCU1::applicationRunning())
            bcu.userRam->runState() = 1;
            bcu.userEeprom->runError() = 0xff;
        }
    } // namespace bcu1
} // namespace

TEST_CASE("ComObjects BCU1: a written value is sent with the length of the object",
          "[SBLIB][KNX][ComObjects][BCU1]")
{
    using namespace bcu1;
    BcuOnLine<BCU1> t;
    configure(t.device);

    // The BCU sends a group telegram after the wait time of its rate limit (BcuDefault::setGroupTelRateLimit()),
    // the system time does not run on the emulated line
    const uint32_t waitTime = DEFAULT_GROUP_TEL_WAIT_MILLIS;

    t.device.comObjects->objectWrite(OBJECT_2, SENT_VALUE);
    setMillis(millis() + waitTime);
    REQUIRE(t.sentFrame() ==
            fromBcu(GROUP_2, {T_DATA_GROUP, GROUP_VALUE_WRITE, HIGH_BYTE(SENT_VALUE), lowByte(SENT_VALUE)}));

    t.device.comObjects->objectWrite(OBJECT_BIT, BIT_ON);
    setMillis(millis() + waitTime);
    REQUIRE(t.sentFrame() == fromBcu(GROUP_BIT, {T_DATA_GROUP, GROUP_VALUE_WRITE | BIT_ON}));
    setMillis(millis() + waitTime);
    REQUIRE(t.sentFrame().empty());
}

TEST_CASE("ComObjects BCU1: a value one octet shorter or longer than the object is discarded",
          "[SBLIB][KNX][ComObjects][BCU1]")
{
    using namespace bcu1;
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<BCU1> t;
    configure(t.device);

    const Frame wrong[] = {
            {T_DATA_GROUP, GROUP_VALUE_WRITE, HIGH_BYTE(RECEIVED_VALUE)}, // 1 octet for 2
            {T_DATA_GROUP, GROUP_VALUE_WRITE, HIGH_BYTE(RECEIVED_VALUE), lowByte(RECEIVED_VALUE),
             EXTRA_OCTET}, // 3 octets for 2
    };
    for (const Frame& tpdu: wrong)
    {
        t.receive(toGroup(extended, GROUP_2, tpdu));
        REQUIRE(t.device.comObjects->objectRead(OBJECT_2) == 0);
    }
    t.receive(toGroup(extended, GROUP_BIT, {T_DATA_GROUP, GROUP_VALUE_WRITE, BIT_ON})); // 1 octet for 1 bit
    REQUIRE(t.device.comObjects->objectRead(OBJECT_BIT) == 0);
    REQUIRE(updatedObjects(t).empty());

    REQUIRE(t.receive(toGroup(false, GROUP_2,
                              {T_DATA_GROUP, GROUP_VALUE_WRITE, HIGH_BYTE(RECEIVED_VALUE), lowByte(RECEIVED_VALUE)})));
    REQUIRE(t.receive(toGroup(false, GROUP_BIT, {T_DATA_GROUP, GROUP_VALUE_WRITE | BIT_ON})));
    REQUIRE(t.device.comObjects->objectRead(OBJECT_2) == RECEIVED_VALUE);
    REQUIRE(t.device.comObjects->objectRead(OBJECT_BIT) == BIT_ON);
    REQUIRE(updatedObjects(t) == std::vector<int>{OBJECT_2, OBJECT_BIT});
    REQUIRE(t.sentFrame().empty());
}
