/*
 * Helpers shared by the characterization tests of MASK0701 and MASK0705
 *
 * The helpers take the base fixture, so they work with a Mask0701Fixture and a Mask0705Fixture.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef TEST_SBLIB_KNX_MASK07XX_TEST_HELPERS_H_
#define TEST_SBLIB_KNX_MASK07XX_TEST_HELPERS_H_

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0701_fixture.h"

#include <bus_irq_probe.h>

#include <sblib/eib/apci.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/knx_npdu.h>
#include <sblib/timer.h>
#include <sblib/usr_callback.h>

#include <cstdint>
#include <vector>

namespace mask07xx
{
using Data = std::vector<uint8_t>;

/** Leaves the INIT state of the bus, so telegrams can be sent */
inline void startBus(const Mask0701Fixture& f)
{
    _LPC_TMR16B1.IR = 4;
    busTimerInterrupt(*f.bcu->bus);
    _LPC_TMR16B1.IR = 4;
    busTimerInterrupt(*f.bcu->bus);
}

/** The telegram the bus is sending, empty if none */
inline Data sending(const Mask0701Fixture& f)
{
    const uint8_t* telegram = f.bcu->bus->sendCurTelegram;
    if (telegram == nullptr)
    {
        return {};
    }
    return Data(telegram, telegram + telegramSize(telegram));
}

/** Finishes sending like the bus interrupt does, including the acknowledge of the receiver */
inline void finishSending(const Mask0701Fixture& f)
{
    Bus* bus = f.bcu->bus;
    LPC_TMR16B1->IR = 0x00; // no capture event: the next interrupt is a timeout
    if (bus->state == Bus::WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE)
    {
        busTimerInterrupt(*bus);
    }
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
    REQUIRE(bus->sendCurTelegram == nullptr);
}

inline uint16_t destination(const Data& telegram)
{
    return makeWord(telegram[3], telegram[4]);
}

inline uint16_t apci(const Data& telegram)
{
    return makeWord(telegram[6] & 0x03, telegram[7] & 0xC0);
}

/** The transmission and update flags of a com object, 4 bits */
inline uint8_t flags(const Mask0701Fixture& f, const int objno)
{
    const uint8_t both = f.bcu->comObjects->objectFlagsTable()[objno >> 1];
    if (objno & 1)
    {
        return both >> 4;
    }
    return both & 0x0F;
}

/**
 * A group telegram with two data bytes, as the bus layer hands it to the com objects.
 * @p shortValue is the 6 bit value in the APCI byte, used by objects of up to 6 bits.
 */
inline Data groupTelegram(const uint16_t groupAddress, const uint16_t apciValue, const uint8_t data0,
                          const uint8_t data1, const uint8_t shortValue)
{
    return {0xBC,
            0x11,
            0x01,
            static_cast<uint8_t>(HIGH_BYTE(groupAddress)),
            static_cast<uint8_t>(lowByte(groupAddress)),
            0xE3,
            static_cast<uint8_t>(apciValue >> 8),
            static_cast<uint8_t>((apciValue & 0xC0) | (shortValue & 0x3F)),
            data0,
            data1};
}

/** Address of the config byte of a com object in the fixture's com object table */
inline uint32_t configAddress(const int objno)
{
    return Mask0701Fixture::COM_TABLE + 3 + objno * 4 + 2;
}

/** Values and flags of all four com objects */
inline std::vector<unsigned int> state(const Mask0701Fixture& f)
{
    std::vector<unsigned int> result;
    for (int objno = 0; objno < 4; objno++)
    {
        result.push_back(f.bcu->comObjects->objectRead(objno));
        result.push_back(flags(f, objno));
    }
    return result;
}

/**
 * Hands a group telegram to the com objects like BcuDefault does; @p apciValue without data bits.
 * @p apduLength 1 sends a value of up to 6 bits, 2 one data byte, 3 both data bytes.
 */
inline void receive(const Mask0701Fixture& f, const uint16_t groupAddress, const uint16_t apciValue,
                    const uint8_t shortValue = 0, const uint8_t apduLength = 3)
{
    Data telegram = groupTelegram(groupAddress, apciValue, 0x12, 0x34, shortValue);
    telegram[5] = static_cast<uint8_t>(0xE0 | apduLength);
    f.bcu->comObjects->processGroupTelegram(groupAddress, apciValue, telegram.data());
}

/** Payload of a DMP_LoadStateMachineWrite_RCo_IO */
inline Data loadControlIo(const uint8_t control)
{
    Data data(DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_LENGTH, 0);
    data[0] = control;
    return data;
}

/** Writes the user EEPROM and the MemMapper to the emulated flash */
inline void flush(const Mask0701Fixture& f)
{
    REQUIRE(f.bcu->flushUserMemory(UsrCallbackType::flash));
}

/**
 * Chooses the backend of the user EEPROM for the fixtures booted during the lifetime of the object, instead of the
 * environment variable SBLIB_TEST_USER_EEPROM: "flash", "spi", "store", anything else for the RAM mirror.
 */
class BackendChoice
{
public:
    explicit BackendChoice(const char* name)
    {
        Mask0701Fixture::backendOverride = name;
    }
    ~BackendChoice()
    {
        Mask0701Fixture::backendOverride = nullptr;
    }
    BackendChoice(const BackendChoice&) = delete;
    BackendChoice& operator=(const BackendChoice&) = delete;

    /** Chooses another backend, for the next boot (e.g. Mask0701Fixture::restart). */
    void choose(const char* name)
    {
        Mask0701Fixture::backendOverride = name;
    }
};

struct ResetResponse
{
    uint8_t errorCode; //!< error code of the A_Restart response
    uint8_t seconds;   //!< process time of the response
};

/** Sends an A_Restart with master reset and returns the response */
inline ResetResponse masterReset(const Mask0701Fixture& f, const uint8_t eraseCode, const uint8_t channel)
{
    uint8_t telegram[16] = {};
    uint8_t sendBuffer[16] = {};
    initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD); // a control byte of 0 is an extended frame
    initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
    telegram[8] = eraseCode;
    telegram[9] = channel;
    REQUIRE(f.bcu->processApci(APCI_MASTER_RESET_PDU, telegram, 10 + 1, sendBuffer));
    REQUIRE(sendBuffer[9] == 0);
    return {sendBuffer[8], sendBuffer[10]};
}

/** Records the time of every flush of the user memory, BcuDefault::flushUserMemory notifies each of them */
class FlushTimes final : public UsrCallback
{
public:
    void Notify(const UsrCallbackType type) override
    {
        if (type == UsrCallbackType::flash)
        {
            times.push_back(millis());
        }
    }

    std::vector<uint32_t> times;
};

/**
 * Runs loop() every 10 ms until millis() reaches @p end, returns the times of the flushes in between. Only while no
 * emulated SPI chip is accessed, it sets millis() to its own clock.
 */
inline std::vector<uint32_t> loopUntil(const Mask0701Fixture& f, FlushTimes& flushes, const uint32_t end)
{
    flushes.times.clear();
    while (millis() < end)
    {
        f.bcu->loop();
        setMillis(millis() + 10);
    }
    return flushes.times;
}

/**
 * Sends a Memory_Write with DEVCTRL_MEM_AUTO_RESPONSE set, like ETS with verify mode.
 *
 * @return the number of bytes of the automatic Memory_Response, 0 if the write failed
 */
inline uint8_t memoryWriteResponseCount(const Mask0701Fixture& f, const uint32_t address, const Data& data)
{
    f.bcu->userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
    uint8_t telegram[32] = {};
    uint8_t sendBuffer[32] = {};
    initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
    initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
    REQUIRE(data.size() <= 15);
    telegram[7] = static_cast<uint8_t>(data.size());
    telegram[8] = HIGH_BYTE(address);
    telegram[9] = lowByte(address);
    std::copy(data.begin(), data.end(), &telegram[10]);
    const bool response =
            f.bcu->processApci(APCI_MEMORY_WRITE_PDU, telegram, static_cast<uint8_t>(10 + data.size() + 1), sendBuffer);
    f.bcu->userRam->deviceControl() &= ~DEVCTRL_MEM_AUTO_RESPONSE;
    REQUIRE(response);
    REQUIRE(makeWord(sendBuffer[8], sendBuffer[9]) == address);
    return sendBuffer[7] & 0x0f;
}
} // namespace mask07xx

#endif /* TEST_SBLIB_KNX_MASK07XX_TEST_HELPERS_H_ */
