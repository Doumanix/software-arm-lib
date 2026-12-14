/*
 * Helpers shared by the tests of MASK0701 and MASK0705 that need only the public members of the bcu classes:
 * backend choice, load control payload, master reset and Memory_Write with auto response
 *
 * The helpers take the base fixture, so they work with a Mask0701Fixture and a Mask0705Fixture.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef TEST_SBLIB_KNX_MASK07XX_MEMORY_HELPERS_H_
#define TEST_SBLIB_KNX_MASK07XX_MEMORY_HELPERS_H_

#include "mask0701_fixture.h"

#include <sblib/bits.h>
#include <sblib/eib/apci.h>
#include <sblib/eib/knx_lpdu.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace mask07xx
{
using Data = std::vector<uint8_t>;

/** Payload of a DMP_LoadStateMachineWrite_RCo_IO */
inline Data loadControlIo(const uint8_t control)
{
    Data data(DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_LENGTH, 0);
    data[0] = control;
    return data;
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
    BcuDefault& bcu = *f.bcu; // processApci() is public in BcuDefault
    REQUIRE(bcu.processApci(APCI_MASTER_RESET_PDU, telegram, 10 + 1, sendBuffer));
    REQUIRE(sendBuffer[9] == 0);
    return {sendBuffer[8], sendBuffer[10]};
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
    BcuDefault& bcu = *f.bcu; // processApci() is public in BcuDefault
    const bool response =
            bcu.processApci(APCI_MEMORY_WRITE_PDU, telegram, static_cast<uint8_t>(10 + data.size() + 1), sendBuffer);
    f.bcu->userRam->deviceControl() &= ~DEVCTRL_MEM_AUTO_RESPONSE;
    REQUIRE(response);
    REQUIRE(makeWord(sendBuffer[8], sendBuffer[9]) == address);
    return sendBuffer[7] & 0x0f;
}

} // namespace mask07xx

#endif /* TEST_SBLIB_KNX_MASK07XX_MEMORY_HELPERS_H_ */
