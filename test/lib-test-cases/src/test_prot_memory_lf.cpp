/*
 *  test_prot_memory_lf.cpp - Management services with long APDUs and the frame format of the responses
 *                            (KNX 3/2/2 2.2.5.1, 3/3/7 3.4.4, 3.5.3, 3.5.4, 3/5/1 4.3.7).
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include <protocol.h>
#include <bus_irq_probe.h>
#include <sblib/eib/bus_const.h>
#include <sblib/eib/knx_npdu.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/userRam.h>
#include <cstring>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{

    using Frame = std::vector<uint8_t>;

    void (*scenario)() = nullptr; //!< test steps that run on the initialized BCU under test

    void runScenario([[maybe_unused]] void* state, [[maybe_unused]] const unsigned int param)
    {
        scenario();
    }

    void tcSetup(Telegram* tel, const uint16_t telCount)
    {
        bcuUnderTest->setOwnAddress(0xA000); // 10.0.0
        telegramPreparation(bcuUnderTest, tel, telCount);
    }

    Telegram scenarioTelegrams[] =
    {
        {LOOP, 0, 0, 0, runScenario, {}},
        {END, 0, 0, 0, nullptr, {0}}
    };

    Test_Case scenarioTestCase =
    {
        "management services with long APDUs",
        0x0004, 0x2060, 0x01,
        0,       // powerOnDelay
        nullptr, // eepromSetup
        tcSetup,
        nullptr,
        nullptr,
        nullptr,
        scenarioTelegrams
    };

    /**
     * @brief Run test steps on a new BCU of the given type.
     * @param bcuType BCU type
     * @param steps   Test steps, they use @ref bcuUnderTest
     */
    void run(const BcuType bcuType, void (*steps)())
    {
        scenario = steps;
        executeTest(bcuType, &scenarioTestCase);
        scenario = nullptr;
    }

    /**
     * @brief Frame from 10.0.1 to 10.0.0, system priority, hop count 6.
     * @param extended True for an L_Data_Extended frame, false for a standard frame
     * @param tpdu     TPCI octet and the following APDU octets
     */
    Frame request(const bool extended, const Frame& tpdu)
    {
        Frame frame;
        const auto apduLength = static_cast<uint8_t>(tpdu.size() - 1);
        if (extended)
        {
            frame = {0x30, 0x60, 0xA0, 0x01, 0xA0, 0x00, apduLength};
        }
        else
        {
            frame = {0xB0, 0xA0, 0x01, 0xA0, 0x00, static_cast<uint8_t>(0x60 | apduLength)};
        }
        frame.insert(frame.end(), tpdu.begin(), tpdu.end());
        return frame;
    }

    /**
     * @brief Expected frame from 10.0.0 to 10.0.1, system priority, hop count 6.
     * @param extended True for an L_Data_Extended frame, false for a standard frame
     * @param tpdu     TPCI octet and the following APDU octets
     */
    Frame response(const bool extended, const Frame& tpdu)
    {
        Frame frame;
        const auto apduLength = static_cast<uint8_t>(tpdu.size() - 1);
        if (extended)
        {
            frame = {0x30, 0x60, 0xA0, 0x00, 0xA0, 0x01, apduLength};
        }
        else
        {
            frame = {0xB0, 0xA0, 0x00, 0xA0, 0x01, static_cast<uint8_t>(0x60 | apduLength)};
        }
        frame.insert(frame.end(), tpdu.begin(), tpdu.end());
        return frame;
    }

    /**
     * @brief Let the BCU under test receive a frame, the checksum is added.
     * @param frame Frame without the checksum
     */
    void receive(Frame frame)
    {
        Bus* bus = bcuUnderTest->bus;
        uint8_t checksum = 0xff;
        for (const uint8_t octet : frame)
        {
            checksum ^= octet;
        }
        frame.push_back(checksum);
        REQUIRE(frame.size() <= TelegramBufferSize);

        LPC_TMR16B1->IR = 0x00;
        memcpy(bus->telegram, frame.data(), frame.size());
        bus->telegramLen = static_cast<TelegramLength>(frame.size());
        bcuUnderTest->processTelegram(bus->telegram, bus->telegramLen);
        REQUIRE(bus->telegramLen == 0);
    }

    /**
     * @brief The frame the bus of the BCU under test sends next. Sending finishes with an acknowledge.
     * @return The frame without the checksum, empty if the bus sends nothing
     */
    Frame sent()
    {
        Bus* bus = bcuUnderTest->bus;
        LPC_TMR16B1->IR = 0x00;
        if (bus->state == Bus::WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE)
        {
            busTimerInterrupt(*bus);
        }
        if (bus->sendCurTelegram == nullptr)
        {
            return {};
        }

        const Frame frame(bus->sendCurTelegram, bus->sendCurTelegram + telegramSize(bus->sendCurTelegram));

        // the same as _handleBusSendingInterrupt() in protocol.cpp
        if (bus->state == Bus::SEND_START_BIT)
        {
            _LPC_TMR16B1.TC += 10;
            bus->state = Bus::SEND_END_OF_TX;
            busTimerInterrupt(*bus);
            if (bus->state == Bus::SEND_WAIT_FOR_RX_ACK_WINDOW)
            {
                bus->telegram[0] = bus->currentByte = SB_BUS_ACK;
                bus->telegramLen = 1;
                bus->state = Bus::RECV_WAIT_FOR_STARTBIT_OR_TELEND;
                bus->nextByteIndex = 1;
                bus->parity = 1;
                _LPC_TMR16B1.IR = 0;
                busTimerInterrupt(*bus);
                bus->telegramLen = 0;
                LPC_TMR16B1->IR = 0x00;
            }
        }
        REQUIRE(((bus->state == Bus::IDLE) || (bus->state == Bus::WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE)));
        REQUIRE(bus->sendCurTelegram == nullptr);
        return frame;
    }

    /**
     * @brief Open a connection and send one T_Data_Connected with sequence number 0.
     * @param extended True for L_Data_Extended frames, false for standard frames
     * @param tpdu     TPCI octet (APCI bits only) and the following APDU octets
     * @return The response of the BCU under test, empty if there is none
     */
    Frame connectedRequest(const bool extended, Frame tpdu)
    {
        receive(request(extended, {0x80})); // T_Connect
        CHECK(sent().empty());

        tpdu[0] |= 0x40; // T_Data_Connected, sequence number 0
        receive(request(extended, tpdu));
        CHECK(sent() == Frame({0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2})); // T_ACK, sequence number 0
        bcuUnderTest->loop();
        return sent();
    }

    /**
     * @brief Open a connection and send one A_PropertyValue_Read with standard frames.
     * @return The response of the BCU under test
     */
    Frame propertyValueRead(const uint8_t objectIndex, const PropertyID propertyId, const uint8_t count)
    {
        return connectedRequest(false, {0x03, 0xD5, objectIndex, static_cast<uint8_t>(propertyId),
                                        static_cast<uint8_t>(count << 4), 0x01});
    }

    // PID_MAX_APDULENGTH of the device object holds SBLIB_MAX_APDU_LENGTH as unsigned int
    void maxApduLength()
    {
        const Frame expected = response(false, {0x43, 0xD6, 0x00, PID_MAX_APDULENGTH, 0x10, 0x01, 0x00,
                                                SBLIB_MAX_APDU_LENGTH});
        CHECK(propertyValueRead(OT_DEVICE, PID_MAX_APDULENGTH, 1) == expected);
    }

} // namespace

TEST_CASE("PID_MAX_APDULENGTH of the device object", "[protocol][APCI][property]")
{
    SECTION("BCU 2")
    {
        run(BCU_2, maxApduLength);
    }
    SECTION("BCU 0x0701")
    {
        run(BCU_0701, maxApduLength);
    }
    SECTION("BCU 0x0705")
    {
        run(BCU_0705, maxApduLength);
    }
    SECTION("SYSTEM B")
    {
        run(BCU_07B0, maxApduLength);
    }
}

#if SBLIB_MAX_APDU_LENGTH > 15

namespace
{

    // A_Memory_Read: 1..63 octets in a 6 bit field, at most the maximum APDU length - 3 (KNX 3/3/7 3.5.3)
    constexpr uint8_t maxMemoryNumber()
    {
        uint8_t number = 63;
        if (SBLIB_MAX_APDU_LENGTH - 3 < 63)
        {
            number = SBLIB_MAX_APDU_LENGTH - 3;
        }
        return number;
    }

    constexpr uint8_t memoryMaxNumber = maxMemoryNumber();

    constexpr uint16_t memoryOffset = 0x80; //!< offset of the tested block in the user EEPROM

    uint16_t memoryAddress(const uint16_t offset)
    {
        return static_cast<uint16_t>(bcuUnderTest->userEeprom->startAddr() + offset);
    }

    /**
     * @brief Expected A_Memory_Response: an extended frame with more than 12 octets, else a standard frame.
     * @param address Start address
     * @param data    The octets read
     */
    Frame memoryResponse(const uint16_t address, const Frame& data)
    {
        Frame tpdu = {0x42, static_cast<uint8_t>(0x40 | data.size()), static_cast<uint8_t>(address >> 8),
                      static_cast<uint8_t>(address & 0xff)};
        tpdu.insert(tpdu.end(), data.begin(), data.end());
        return response(data.size() > 12, tpdu);
    }

    Frame memoryReadRequest(const uint8_t number, const uint16_t address)
    {
        return {0x02, number, static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address & 0xff)};
    }

    Frame memoryWriteRequest(const uint8_t number, const uint16_t address, const Frame& data)
    {
        Frame tpdu = {0x02, static_cast<uint8_t>(0x80 | number), static_cast<uint8_t>(address >> 8),
                      static_cast<uint8_t>(address & 0xff)};
        tpdu.insert(tpdu.end(), data.begin(), data.end());
        return tpdu;
    }

    /** Fill the tested block of the user EEPROM with a pattern and return the first count octets */
    Frame fillMemory(const uint8_t count)
    {
        Frame data;
        for (uint8_t i = 0; i < 64; i++)
        {
            bcuUnderTest->userEeprom->userEepromData[memoryOffset + i] = static_cast<uint8_t>(0x10 + i);
        }
        for (uint8_t i = 0; i < count; i++)
        {
            data.push_back(static_cast<uint8_t>(0x10 + i));
        }
        return data;
    }

    Frame memory(const uint8_t count)
    {
        const uint8_t* eeprom = bcuUnderTest->userEeprom->userEepromData + memoryOffset;
        return Frame(eeprom, eeprom + count);
    }

    Frame pattern(const uint8_t count, const uint8_t first)
    {
        Frame data;
        for (uint8_t i = 0; i < count; i++)
        {
            data.push_back(static_cast<uint8_t>(first + i));
        }
        return data;
    }

    // (a) 13 octets need an extended response: LG in octet 6, TPCI in octet 7, number octets of data
    void memoryRead13()
    {
        const Frame data = fillMemory(13);
        const Frame actual = connectedRequest(true, memoryReadRequest(13, memoryAddress(memoryOffset)));
        CHECK(actual == memoryResponse(memoryAddress(memoryOffset), data));
        REQUIRE(actual.size() == 8 + 3 + 13);
        CHECK(actual[6] == 3 + 13);
        CHECK(actual[7] == 0x42);
        CHECK(actual[8] == (0x40 | 13));
    }

    // (a) the maximum number of the specification
    void memoryReadMaximum()
    {
        const Frame data = fillMemory(memoryMaxNumber);
        const Frame actual = connectedRequest(true, memoryReadRequest(memoryMaxNumber, memoryAddress(memoryOffset)));
        CHECK(actual == memoryResponse(memoryAddress(memoryOffset), data));
        CHECK(actual.size() == 8u + 3u + memoryMaxNumber);
    }

#   if SBLIB_MAX_APDU_LENGTH - 3 < 63
    // (a) a number above the maximum is answered with number 0
    void memoryReadTooMany()
    {
        fillMemory(0);
        const uint16_t address = memoryAddress(memoryOffset);
        CHECK(connectedRequest(true, memoryReadRequest(memoryMaxNumber + 1, address)) == memoryResponse(address, {}));
    }
#   endif

    // (c) up to 12 octets the response is a standard frame, also for an extended request
    void memoryRead12Extended()
    {
        const Frame data = fillMemory(12);
        const Frame actual = connectedRequest(true, memoryReadRequest(12, memoryAddress(memoryOffset)));
        CHECK(actual == memoryResponse(memoryAddress(memoryOffset), data));
        CHECK(actual[0] == 0xB0);
        CHECK(actual[5] == (0x60 | 15));
    }

    // (b) BCU 1 writes 13 octets, no automatic response
    void memoryWrite13()
    {
        fillMemory(0);
        const Frame data = pattern(13, 0xA0);
        CHECK(connectedRequest(true, memoryWriteRequest(13, memoryAddress(memoryOffset), data)).empty());
        CHECK(memory(13) == data);
    }

    // (b) with DEVCTRL_MEM_AUTO_RESPONSE the BCU answers a write with the octets read back
    void memoryWriteAutoResponse()
    {
        fillMemory(0);
        bcuUnderTest->userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
        const Frame data = pattern(40, 0xA0);
        const uint16_t address = memoryAddress(memoryOffset);
        CHECK(connectedRequest(true, memoryWriteRequest(40, address, data)) == memoryResponse(address, data));
        CHECK(memory(40) == data);
    }

    // (b) a write with a number that does not match the frame length is ignored
    void memoryWriteWrongLength()
    {
        const Frame before = fillMemory(20);
        bcuUnderTest->userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
        const Frame data = pattern(19, 0xA0);
        CHECK(connectedRequest(true, memoryWriteRequest(20, memoryAddress(memoryOffset), data)).empty());
        CHECK(memory(20) == before);
    }

    /** Expected A_PropertyValue_Response: an extended frame with a value of more than 10 octets */
    Frame propertyResponse(const uint8_t objectIndex, const PropertyID propertyId, const uint8_t count,
                           const Frame& value)
    {
        Frame tpdu = {0x43, 0xD6, objectIndex, static_cast<uint8_t>(propertyId), static_cast<uint8_t>(count << 4),
                      0x01};
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        return response(value.size() > 10, tpdu);
    }

    Frame propertyValue(const uint8_t objectIndex, const PropertyID propertyId, const uint8_t octets)
    {
        const PropertyDef* def = static_cast<BCU2*>(bcuUnderTest)->properties->propertyDef(objectIndex, propertyId);
        REQUIRE(def != nullptr);
        const uint8_t* value = def->valuePointer(bcuUnderTest);
        return Frame(value, value + octets);
    }

    /// Address of the element @p element of the MCB of the table @p tableIdx in the user EEPROM of SYSTEM B
    uint32_t systemBMcbElementAddress(const uint32_t tableIdx, const uint32_t element)
    {
        return static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom)->store().mcbElementAddress(tableIdx, element);
    }

    // (d) the address table of SYSTEM B has one MCB element, 2 elements of PID_MCB_TABLE (16 octets) are rejected:
    // number of elements 0, standard response
    void systemBPropertyRead()
    {
        const Frame actual = connectedRequest(true, {0x03, 0xD5, OT_ADDR_TABLE, PID_MCB_TABLE, 0x20, 0x01});
        CHECK(actual == propertyResponse(OT_ADDR_TABLE, PID_MCB_TABLE, 0, {}));
    }

    void systemBPropertyReadStandard()
    {
        const Frame value = pattern(8, 0x30);
        REQUIRE(bcuUnderTest->userEeprom->write(systemBMcbElementAddress(0, 1), value.data(), 8));
        const Frame actual = connectedRequest(true, {0x03, 0xD5, OT_ADDR_TABLE, PID_MCB_TABLE, 0x10, 0x01});
        CHECK(actual == propertyResponse(OT_ADDR_TABLE, PID_MCB_TABLE, 1, pattern(8, 0x30)));
        CHECK(actual[5] == (0x60 | 13));
    }

    /** The stored octets of PID_MCB_TABLE of the address table of SYSTEM B from its element 1 on */
    Frame systemBStoredMcb(const uint8_t octets)
    {
        Frame value(octets);
        REQUIRE(bcuUnderTest->userEeprom->read(systemBMcbElementAddress(0, 1), value.data(), octets));
        return value;
    }

    // (d) SYSTEM B rejects 2 elements of PID_MCB_TABLE (16 octets): number of elements 0, standard response,
    // the stored value is unchanged
    void systemBPropertyWrite()
    {
        const Frame before = systemBStoredMcb(16);
        Frame tpdu = {0x03, 0xD7, OT_ADDR_TABLE, PID_MCB_TABLE, 0x20, 0x01};
        const Frame value = pattern(16, 0x50);
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        CHECK(connectedRequest(true, tpdu) == propertyResponse(OT_ADDR_TABLE, PID_MCB_TABLE, 0, {}));
        CHECK(systemBStoredMcb(16) == before);
    }

    // (d) a value shorter than nr_of_elem * size is rejected: number of elements 0, standard response
    void systemBPropertyWriteTooShort()
    {
        Frame tpdu = {0x03, 0xD7, OT_ADDR_TABLE, PID_MCB_TABLE, 0x10, 0x01};
        const Frame value = pattern(7, 0x50);
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        CHECK(connectedRequest(true, tpdu) == propertyResponse(OT_ADDR_TABLE, PID_MCB_TABLE, 0, {}));
    }

    // (e) PID_MCB_TABLE of the application program 1 (object 4) has 3 elements of 8 octets (KNX 03_05_01 4.2.27)
    constexpr uint8_t mcbObject = 4;

    /** Expected A_PropertyValue_Response with the start index @p start */
    Frame mcbResponse(const uint8_t count, const uint8_t start, const Frame& value)
    {
        Frame tpdu = {0x43, 0xD6, mcbObject, PID_MCB_TABLE, static_cast<uint8_t>(count << 4), start};
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        return response(value.size() > 10, tpdu);
    }

    Frame mcbWriteRequest(const uint8_t count, const uint8_t start, const Frame& value)
    {
        Frame tpdu = {0x03, 0xD7, mcbObject, PID_MCB_TABLE, static_cast<uint8_t>(count << 4), start};
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        return tpdu;
    }

    /** The elements @p first to @p first + count - 1 of the object 4 as stored in the user EEPROM */
    Frame mcbElements(const uint8_t first, const uint8_t count)
    {
        Frame value(count * UserEepromSYSTEMB::MCB_ELEMENT_SIZE);
        REQUIRE(bcuUnderTest->userEeprom->read(systemBMcbElementAddress(mcbObject - 1, first),
                                               value.data(), static_cast<uint32_t>(value.size())));
        return value;
    }

    void setMcbElements(const Frame& value)
    {
        REQUIRE(bcuUnderTest->userEeprom->write(systemBMcbElementAddress(mcbObject - 1, 1), value.data(),
                                                static_cast<uint32_t>(value.size())));
    }

    // (e) the three elements are read with count 3 in one extended frame (Count="3" of the ETS application)
    void systemBMcbReadThree()
    {
        setMcbElements(pattern(24, 0x30));
        const Frame actual = connectedRequest(true, {0x03, 0xD5, mcbObject, PID_MCB_TABLE, 0x30, 0x01});
        CHECK(actual == mcbResponse(3, 0x01, pattern(24, 0x30)));
        REQUIRE(actual.size() == 8 + 5 + 24);
        CHECK(actual[6] == 5 + 24);
    }

    // (e) the elements 2 and 3 with count 2
    void systemBMcbReadTwo()
    {
        setMcbElements(pattern(24, 0x30));
        CHECK(connectedRequest(true, {0x03, 0xD5, mcbObject, PID_MCB_TABLE, 0x20, 0x02}) ==
              mcbResponse(2, 0x02, pattern(16, 0x38)));
    }

    // (e) 4 elements from element 1 do not exist
    void systemBMcbReadBeyondFour()
    {
        CHECK(connectedRequest(true, {0x03, 0xD5, mcbObject, PID_MCB_TABLE, 0x40, 0x01}) == mcbResponse(0, 0x01, {}));
    }

    // (e) 2 elements from element 3 do not exist
    void systemBMcbReadBeyondTwo()
    {
        CHECK(connectedRequest(true, {0x03, 0xD5, mcbObject, PID_MCB_TABLE, 0x20, 0x03}) == mcbResponse(0, 0x03, {}));
    }

    // (e) in Loading the three elements are written with count 3, the response holds the elements read back
    void systemBMcbWriteThree()
    {
        static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom)->setLoadState(mcbObject, LS_LOADING);
        const Frame value = pattern(24, 0x50);
        CHECK(connectedRequest(true, mcbWriteRequest(3, 0x01, value)) == mcbResponse(3, 0x01, value));
        CHECK(mcbElements(1, 3) == value);
    }

    // (e) in Loading count 2 from element 2 writes the elements 2 and 3 and keeps the element 1
    void systemBMcbWriteTwo()
    {
        setMcbElements(pattern(24, 0x30));
        static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom)->setLoadState(mcbObject, LS_LOADING);
        const Frame value = pattern(16, 0x70);
        CHECK(connectedRequest(true, mcbWriteRequest(2, 0x02, value)) == mcbResponse(2, 0x02, value));
        CHECK(mcbElements(1, 1) == pattern(8, 0x30));
        CHECK(mcbElements(2, 2) == value);
    }

    /** A rejected write of PID_MCB_TABLE in the load state @p state: count 0, the elements are unchanged */
    void mcbWriteRejected(const LoadState state, const uint8_t count, const uint8_t start, const uint8_t octets)
    {
        setMcbElements(pattern(24, 0x30));
        static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom)->setLoadState(mcbObject, state);
        CHECK(connectedRequest(true, mcbWriteRequest(count, start, pattern(octets, 0x50))) ==
              mcbResponse(0, start, {}));
        CHECK(mcbElements(1, 3) == pattern(24, 0x30));
    }

    // (e) 3 elements outside of Loading
    void systemBMcbWriteUnloaded()
    {
        mcbWriteRejected(LS_UNLOADED, 3, 0x01, 24);
    }

    void systemBMcbWriteLoaded()
    {
        mcbWriteRejected(LS_LOADED, 2, 0x01, 16);
    }

    // (e) in Loading 17 octets for 2 elements and 2 elements from element 3 are rejected
    void systemBMcbWriteWrongLength()
    {
        mcbWriteRejected(LS_LOADING, 2, 0x01, 17);
    }

    void systemBMcbWriteBeyond()
    {
        mcbWriteRejected(LS_LOADING, 2, 0x03, 16);
    }

    // (f) PID_TABLE of the association table object (index 2) in format 1 (KNX 03_05_01 4.17.5.2.5): 3 associations
    // of 4 octets in a segment of 16 octets at 0x3700, the table starts with the number of associations
    constexpr uint8_t assocObject = 2;
    const Frame assocTable = {0x00, 0x03, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x01, 0x00, 0x02};

    void setAssocTable(const LoadState state)
    {
        auto* eeprom = static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom);
        REQUIRE(eeprom->store().setTableAddr(assocObject - 1, 0x3700));
        REQUIRE(eeprom->store().setAllocationSize(assocObject - 1, 0x10));
        REQUIRE(eeprom->write(0x3700, assocTable.data(), static_cast<uint32_t>(assocTable.size())));
        eeprom->setLoadState(assocObject, state);
    }

    // (f) the three associations are read with count 3 in one extended frame
    void systemBAssocTableReadThree()
    {
        setAssocTable(LS_LOADED);
        const Frame actual = connectedRequest(true, {0x03, 0xD5, assocObject, PID_TABLE, 0x30, 0x01});
        CHECK(actual == propertyResponse(assocObject, PID_TABLE, 3, Frame(assocTable.begin() + 2, assocTable.end())));
        REQUIRE(actual.size() == 8 + 5 + 12);
        CHECK(actual[6] == 5 + 12);
    }

    // (f) 4 elements from element 1 do not exist
    void systemBAssocTableReadBeyond()
    {
        setAssocTable(LS_LOADED);
        CHECK(connectedRequest(true, {0x03, 0xD5, assocObject, PID_TABLE, 0x40, 0x01}) ==
              propertyResponse(assocObject, PID_TABLE, 0, {}));
    }

    // (f) in Loading the content is not valid yet, the table has no elements
    void systemBAssocTableReadLoading()
    {
        setAssocTable(LS_LOADING);
        CHECK(connectedRequest(true, {0x03, 0xD5, assocObject, PID_TABLE, 0x30, 0x01}) ==
              propertyResponse(assocObject, PID_TABLE, 0, {}));
    }

    // (d) BCU 2 has one element per property, at most 10 octets (PID_ORDER_INFO): standard response
    void bcu2PropertyRead()
    {
        const Frame actual = connectedRequest(true, {0x03, 0xD5, OT_DEVICE, PID_ORDER_INFO, 0x10, 0x01});
        CHECK(actual == propertyResponse(OT_DEVICE, PID_ORDER_INFO, 1, propertyValue(OT_DEVICE, PID_ORDER_INFO, 10)));
        CHECK(actual[5] == (0x60 | 15));
    }

    // (d) BCU 2 rejects 2 elements of PID_HARDWARE_TYPE (12 octets): number of elements 0, standard response
    void bcu2PropertyWriteTwoElements()
    {
        Frame tpdu = {0x03, 0xD7, OT_DEVICE, PID_HARDWARE_TYPE, 0x20, 0x01};
        const Frame value = pattern(12, 0x50);
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        CHECK(connectedRequest(true, tpdu) == propertyResponse(OT_DEVICE, PID_HARDWARE_TYPE, 0, {}));
    }

    constexpr auto PID_LONG_VALUE = static_cast<PropertyID>(0xF0); //!< not in the property tables of the BCU 2
    constexpr uint8_t longValueLength = 12;                         //!< more than the 10 octets of a standard frame
    constexpr uint16_t longValueOffset = 0xC0;                      //!< offset of the value in the user EEPROM

    /** The BCU 2 properties with an additional writable property of 12 octets in the user EEPROM */
    class LongValueProperties : public PropertiesBCU2
    {
    public:
        using PropertiesBCU2::PropertiesBCU2;

        const PropertyDef* propertyDef(const int objectIdx, const PropertyID propertyId) override
        {
            if ((objectIdx == OT_DEVICE) && (propertyId == PID_LONG_VALUE))
            {
                return &longValue;
            }
            return PropertiesBCU2::propertyDef(objectIdx, propertyId);
        }

    private:
        const PropertyDef longValue = {PID_LONG_VALUE, PDT_GENERIC_12 | PC_POINTER | PC_WRITABLE,
                                       PPT_USER_EEPROM + longValueOffset};
    };

    /**
     * @brief Let the BCU under test answer one request with the properties of @ref LongValueProperties.
     * @param tpdu TPCI octet and the following APDU octets of an extended frame
     * @return The response
     */
    Frame longValueRequest(const Frame& tpdu)
    {
        BCU2* bcu = static_cast<BCU2*>(bcuUnderTest);
        LongValueProperties properties(bcu);
        PropertiesBCU2* tableProperties = bcu->properties;
        bcu->properties = &properties;
        const Frame actual = connectedRequest(true, tpdu);
        bcu->properties = tableProperties;
        return actual;
    }

    Frame longValue()
    {
        const uint8_t* value = bcuUnderTest->userEeprom->userEepromData + longValueOffset;
        return Frame(value, value + longValueLength);
    }

    // (d) a BCU 2 property value of 12 octets is read into a buffer of PROPERTY_MAX_VALUE_LENGTH octets and
    // answered in an extended frame
    void bcu2LongPropertyRead()
    {
        const Frame value = pattern(longValueLength, 0x60);
        memcpy(bcuUnderTest->userEeprom->userEepromData + longValueOffset, value.data(), value.size());
        const Frame actual = longValueRequest({0x03, 0xD5, OT_DEVICE, PID_LONG_VALUE, 0x10, 0x01});
        CHECK(actual == propertyResponse(OT_DEVICE, PID_LONG_VALUE, 1, value));
    }

    // (d) a BCU 2 property value of 12 octets from an extended frame is stored and answered with the value read back
    void bcu2LongPropertyWrite()
    {
        Frame tpdu = {0x03, 0xD7, OT_DEVICE, PID_LONG_VALUE, 0x10, 0x01};
        const Frame value = pattern(longValueLength, 0x70);
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        bcuUnderTest->userEeprom->modified(false);
        const Frame actual = longValueRequest(tpdu);
        CHECK(actual == propertyResponse(OT_DEVICE, PID_LONG_VALUE, 1, value));
        CHECK(longValue() == value);
        CHECK(bcuUnderTest->userEeprom->isModified());
    }

} // namespace

TEST_CASE("Memory services with long APDUs", "[protocol][APCI][apci-memory][lf]")
{
    SECTION("Memory_Read of 13 octets")
    {
        run(BCU_1, memoryRead13);
        run(BCU_2, memoryRead13);
    }
    SECTION("Memory_Read of the maximum number")
    {
        run(BCU_1, memoryReadMaximum);
        run(BCU_07B0, memoryReadMaximum);
    }
#   if SBLIB_MAX_APDU_LENGTH - 3 < 63
    SECTION("Memory_Read above the maximum number")
    {
        run(BCU_1, memoryReadTooMany);
    }
#   endif
    SECTION("Memory_Read of 12 octets from an extended frame")
    {
        run(BCU_1, memoryRead12Extended);
        run(BCU_0705, memoryRead12Extended);
    }
    SECTION("Memory_Write of 13 octets")
    {
        run(BCU_1, memoryWrite13);
    }
    SECTION("Memory_Write with automatic response")
    {
        run(BCU_2, memoryWriteAutoResponse);
        run(BCU_07B0, memoryWriteAutoResponse);
    }
    SECTION("Memory_Write with a wrong length")
    {
        run(BCU_2, memoryWriteWrongLength);
    }
}

TEST_CASE("Property value services with long APDUs", "[protocol][APCI][property][lf]")
{
    SECTION("SYSTEM B property value read")
    {
        run(BCU_07B0, systemBPropertyRead);
        run(BCU_07B0, systemBPropertyReadStandard);
    }
    SECTION("SYSTEM B property value write")
    {
        run(BCU_07B0, systemBPropertyWrite);
        run(BCU_07B0, systemBPropertyWriteTooShort);
    }
    SECTION("SYSTEM B PID_MCB_TABLE with count > 1")
    {
        run(BCU_07B0, systemBMcbReadThree);
        run(BCU_07B0, systemBMcbReadTwo);
        run(BCU_07B0, systemBMcbReadBeyondFour);
        run(BCU_07B0, systemBMcbReadBeyondTwo);
        run(BCU_07B0, systemBMcbWriteThree);
        run(BCU_07B0, systemBMcbWriteTwo);
        run(BCU_07B0, systemBMcbWriteUnloaded);
        run(BCU_07B0, systemBMcbWriteLoaded);
        run(BCU_07B0, systemBMcbWriteWrongLength);
        run(BCU_07B0, systemBMcbWriteBeyond);
    }
    SECTION("SYSTEM B PID_TABLE with count > 1")
    {
        run(BCU_07B0, systemBAssocTableReadThree);
        run(BCU_07B0, systemBAssocTableReadBeyond);
        run(BCU_07B0, systemBAssocTableReadLoading);
    }
    SECTION("BCU 2 property values")
    {
        run(BCU_2, bcu2PropertyRead);
        run(BCU_2, bcu2PropertyWriteTwoElements);
    }
    SECTION("BCU 2 property value of more than 10 octets")
    {
        run(BCU_2, bcu2LongPropertyRead);
        run(BCU_2, bcu2LongPropertyWrite);
        run(BCU_0701, bcu2LongPropertyRead);
        run(BCU_0701, bcu2LongPropertyWrite);
    }
}

#endif // SBLIB_MAX_APDU_LENGTH > 15
