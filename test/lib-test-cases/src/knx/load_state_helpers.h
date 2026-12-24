/*
 * Helpers of the tests of the load state machines of BCU2 and System B with the user EEPROM in RAM: load events through
 * PID_LOAD_STATE_CONTROL, a download of a table and the load states after a load event and a reset
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef TEST_LIB_TEST_CASES_KNX_LOAD_STATE_HELPERS_H_
#define TEST_LIB_TEST_CASES_KNX_LOAD_STATE_HELPERS_H_

#include "mask0701_fixture.h"
#include "mask07xx_memory_helpers.h"
#include <sblib/eib/bcu2.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/writeDelay.h>
#include <sblib/timer.h>
#include <algorithm>
#include <cstring>
#include <type_traits>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace loadStateHelpers
{
    /**
     * Lets loop() flush the modified user EEPROM like on the device: the write delay elapsed and there is no
     * connection (BcuDefault::loop(), WriteDelay::DELAY_MS)
     */
    inline void flushFromLoop(BcuDefault& bcu)
    {
        setMillis(millis() + WriteDelay::DELAY_MS + 1);
        bcu.loop();
    }

    /** Memory_Write of one byte to @p address, without the transport layer */
    inline bool memoryWrite(BcuDefault& bcu, const int address, uint8_t value)
    {
        return bcu.processApciMemoryWritePDU(address, &value, 1);
    }

    // Octets of the property services behind the TPCI octet (KNX 03_03_07 3.4.4, propertiesBCU2.h): the object index
    // follows the 2 octets of the APCI, nr_of_elem is the upper nibble of the octet in front of the start index
    constexpr uint8_t PROPERTY_OBJECT_INDEX_OFFSET = 2;
    constexpr uint8_t PROPERTY_START_INDEX_OFFSET = PROPERTY_NR_OF_ELEM_OFFSET + 1;
    constexpr uint8_t PROPERTY_NR_OF_ELEM_Pos = 4;
    constexpr uint8_t CHECKSUM_LENGTH = 1; //!< the telegram length of the bus counts the checksum octet
    constexpr size_t PROPERTY_TELEGRAM_SIZE = 32;

    /**
     * A_PropertyValue_Read (@p apci APCI_PROPERTY_VALUE_READ_PDU) or A_PropertyValue_Write of one element at the start
     * index 1 to the interface object @p objectIdx, like Mask0701Fixture::propertyWrite(), for any BCU2
     *
     * @return nr_of_elem and the value of the response
     */
    template<class Bcu>
    Mask0701Fixture::ReadResult propertyService(Bcu& bcu, const ApciCommand apci, const uint8_t objectIdx,
                                                const uint8_t propertyId, const std::vector<uint8_t>& data)
    {
        uint8_t telegram[PROPERTY_TELEGRAM_SIZE] = {};
        uint8_t sendBuffer[PROPERTY_TELEGRAM_SIZE] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        const uint8_t tpci = telegramTpciIndex(telegram);
        telegram[tpci + PROPERTY_OBJECT_INDEX_OFFSET] = objectIdx;
        telegram[tpci + PROPERTY_ID_OFFSET] = propertyId;
        telegram[tpci + PROPERTY_NR_OF_ELEM_OFFSET] = 1 << PROPERTY_NR_OF_ELEM_Pos;
        telegram[tpci + PROPERTY_START_INDEX_OFFSET] = 1;
        const size_t length = tpci + PROPERTY_VALUE_OFFSET + data.size() + CHECKSUM_LENGTH;
        REQUIRE(length <= std::min<size_t>(sizeof(telegram), TelegramBufferSize));
        std::copy(data.begin(), data.end(), &telegram[tpci + PROPERTY_VALUE_OFFSET]);
        std::memcpy(const_cast<uint8_t*>(bcu.bus->telegram), telegram,
                    std::min<size_t>(sizeof(telegram), TelegramBufferSize));
        bcu.bus->telegramLen = static_cast<uint8_t>(length);
        BcuDefault& device = bcu; // processApci() is public in BcuDefault, the tests call it like the transport layer
        REQUIRE(device.processApci(apci, telegram, bcu.bus->telegramLen, sendBuffer));
        bcu.bus->telegramLen = 0;
        const uint8_t responseTpci = telegramTpciIndex(sendBuffer);
        // the APDU length counts the octets behind the TPCI octet, the value starts behind the property header
        const uint8_t dataLength = lpduApduLength(sendBuffer) - (PROPERTY_VALUE_OFFSET - 1);
        const uint8_t* const value = &sendBuffer[responseTpci + PROPERTY_VALUE_OFFSET];
        return {static_cast<uint8_t>(sendBuffer[responseTpci + PROPERTY_NR_OF_ELEM_OFFSET] >> PROPERTY_NR_OF_ELEM_Pos),
                std::vector<uint8_t>(value, value + dataLength)};
    }

    /** A_PropertyValue_Write of one element at the start index 1 (propertyService()) */
    template<class Bcu>
    Mask0701Fixture::ReadResult propertyWrite(Bcu& bcu, const uint8_t objectIdx, const uint8_t propertyId,
                                              const std::vector<uint8_t>& data)
    {
        return propertyService(bcu, APCI_PROPERTY_VALUE_WRITE_PDU, objectIdx, propertyId, data);
    }

    /** A_Key_Write-PDU (KNX 03_03_07 3.5.8): the level in front of the key of 4 octets, high octet first */
    constexpr uint8_t KEY_WRITE_LEVEL_INDEX = 0;
    constexpr uint8_t KEY_WRITE_LEVEL_LENGTH = 1;
    constexpr uint8_t KEY_WRITE_KEY_LENGTH = 4;
    constexpr uint8_t BITS_PER_OCTET = 8;

    /**
     * A_Key_Write of @p key to the access level @p level as a T_Data_Connected with the sequence number 0 (the service
     * is connection oriented only, KNX 03_03_07 v02.01.01 Table 1 p. 10), without the transport layer
     *
     * @return the level of the A_Key_Response-PDU
     */
    template<class Bcu>
    uint8_t keyWrite(Bcu& bcu, const uint8_t level, const uint32_t key)
    {
        uint8_t telegram[PROPERTY_TELEGRAM_SIZE] = {};
        uint8_t sendBuffer[PROPERTY_TELEGRAM_SIZE] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        setApciCommand(telegram, APCI_KEY_WRITE_PDU, 0);
        setSequenceNumber(telegram, 0);
        uint8_t* const data = &telegram[apciDataIndex(telegram)];
        data[KEY_WRITE_LEVEL_INDEX] = level;
        for (uint8_t octet = 0; octet < KEY_WRITE_KEY_LENGTH; octet++)
        {
            const uint8_t shift = (KEY_WRITE_KEY_LENGTH - 1 - octet) * BITS_PER_OCTET;
            data[KEY_WRITE_LEVEL_LENGTH + octet] = static_cast<uint8_t>(key >> shift);
        }
        const auto length = static_cast<TelegramLength>(apciDataIndex(telegram) + KEY_WRITE_LEVEL_LENGTH +
                                                        KEY_WRITE_KEY_LENGTH + CHECKSUM_LENGTH);
        BcuDefault& device = bcu; // processApci() is public in BcuDefault
        REQUIRE(device.processApci(APCI_KEY_WRITE_PDU, telegram, length, sendBuffer));
        return sendBuffer[apciDataIndex(sendBuffer)];
    }

    /** Load state in the response to a load event (DMP_LoadStateMachineWrite_RCo_IO) */
    template<class Bcu>
    int loadEvent(Bcu& bcu, const uint8_t objectIdx, const std::vector<uint8_t>& data)
    {
        const Mask0701Fixture::ReadResult response = propertyWrite(bcu, objectIdx, PID_LOAD_STATE_CONTROL, data);
        REQUIRE(response.count == 1);
        REQUIRE(response.data.size() == 1);
        return response.data[0];
    }

    /** Octet of the segment type of the Additional Load Controls (KNX 03_05_02 3.31.3) */
    constexpr size_t LOAD_CONTROL_SEGMENT_TYPE_INDEX = 1;

    /** Additional Load Control with the segment control record (AllocAbsTaskSeg) of a table at @p address */
    inline std::vector<uint8_t> taskSegmentIo(const uint16_t address)
    {
        std::vector<uint8_t> data = mask07xx::loadControlIo(LC_ADDITIONAL_LOAD_CONTROLS);
        data[LOAD_CONTROL_SEGMENT_TYPE_INDEX] = ST_ALLOC_ABS_TASK_SEG;
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 0] = HIGH_BYTE(address);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 1] = lowByte(address);
        return data;
    }

    /** Additional Load Control with the data relative allocation (KNX 03_05_03 3.5.1.2) of @p size octets */
    inline std::vector<uint8_t> dataRelativeAllocationIo(const uint32_t size, const uint8_t mode, const uint8_t fill)
    {
        std::vector<uint8_t> data = mask07xx::loadControlIo(LC_ADDITIONAL_LOAD_CONTROLS);
        data[LOAD_CONTROL_SEGMENT_TYPE_INDEX] = ST_DATA_RELATIVE_ALLOCATION;
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 0] = static_cast<uint8_t>(size >> 24);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 1] = static_cast<uint8_t>(size >> 16);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 2] = static_cast<uint8_t>(size >> 8);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 3] = static_cast<uint8_t>(size);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 4] = mode;
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 5] = fill;
        return data;
    }

    /** Size of the segment the data relative allocation gets for a table of System B in the tests below */
    constexpr uint32_t SYSTEMB_SEGMENT_SIZE = 0x10;
    constexpr uint8_t ALLOCATION_KEEP_CONTENT = 0x00; //!< mode 00h of the allocation: keep the memory contents

    /** Data relative allocation of a segment of SYSTEMB_SEGMENT_SIZE octets that keeps the memory contents */
    inline std::vector<uint8_t> systemBSegmentIo()
    {
        return dataRelativeAllocationIo(SYSTEMB_SEGMENT_SIZE, ALLOCATION_KEEP_CONTENT, 0);
    }

    /**
     * Download of the table @p objectIdx at @p table like ETS, every step succeeds. System B allocates the segment with
     * the data relative allocation, its only Additional Load Control (KNX 03_05_03 3.5.1.2 Table 4); the first segment
     * starts at UserEepromSYSTEMB::ALLOCATION_START. The other BCUs get the table address with the segment control
     * record.
     */
    template<class Bcu>
    void download(Bcu& bcu, const uint8_t objectIdx, const uint16_t table)
    {
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
        if constexpr (std::is_base_of_v<SYSTEMB, Bcu>)
        {
            CHECK(loadEvent(bcu, objectIdx, systemBSegmentIo()) == LS_LOADING);
        }
        else
        {
            CHECK(loadEvent(bcu, objectIdx, taskSegmentIo(table)) == LS_LOADING);
        }
        CHECK(memoryWrite(bcu, table, 0x01));
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) == LS_LOADED);
    }

    /** Thrown by @ref ResetStop */
    struct ResetReached
    {};

    /**
     * Stops the device at the reset of the Master Reset: BcuDefault::flushUserMemory() calls the callback with
     * UsrCallbackType::reset directly before the reset, the host test can't run the reset itself
     */
    class ResetStop : public UsrCallback
    {
    public:
        void Notify(const UsrCallbackType type) override
        {
            if (type == UsrCallbackType::reset)
            {
                throw ResetReached();
            }
        }
    };

    /** The load states in the RAM mirror after a load event and, for System B, after the Master Reset */
    template<class Bcu>
    void checkLoadStateCopy()
    {
        Bcu bcu;
        bcu.begin(0x004c, 0x03f2, 0x10);
        REQUIRE(bcu.userEeprom->backend() == nullptr);
        const auto table = static_cast<uint16_t>(bcu.userEeprom->startAddr() + 0x40);
        const uint32_t loadState = bcu.userEeprom->startAddr() + bcu.userEeprom->fieldOffset(0x370) + OT_ADDR_TABLE;

        download(bcu, OT_ADDR_TABLE, table);
        CHECK(bcu.userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
        CHECK(loadEvent(bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_UNLOAD)) == LS_UNLOADED);
        CHECK(bcu.userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED);
        CHECK((*bcu.userEeprom)[loadState] == LS_UNLOADED);
        if constexpr (std::is_base_of_v<SYSTEMB, Bcu>)
        {
            download(bcu, OT_ADDR_TABLE, table);
            // the Master Reset resets the tables in softSystemReset(), the callback stops it before the reset itself
            ResetStop resetStop;
            bcu.setUsrCallback(&resetStop);
            REQUIRE(bcu.masterResetErase(T_MASTERRESET_FACTORY_WO_IA, 0) == T_RESTART_NO_ERROR);
            CHECK_THROWS_AS(bcu.softSystemReset(), ResetReached);
            bcu.setUsrCallback(nullptr);
            CHECK(bcu.userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED);
            CHECK((*bcu.userEeprom)[loadState] == LS_UNLOADED);
        }
    }
} // namespace loadStateHelpers

#endif /* TEST_LIB_TEST_CASES_KNX_LOAD_STATE_HELPERS_H_ */
