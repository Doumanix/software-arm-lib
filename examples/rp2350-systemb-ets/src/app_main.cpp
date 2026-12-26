/*
 * rp2350-systemb-ets - SYSTEM B device (mask 07B0h) on the RP2350 for ETS download tests.
 *
 * Uses the main() of the sblib: setup() once, then bcu.loop() and loop() or loop_noapp().
 * The ETS loads the address table, the association table, the group object table and the
 * application program 1 (interface objects 1 to 4) of a small test application.
 *
 * Identity: the CMake cache variables SYSTEMB_ETS_MANUFACTURER, SYSTEMB_ETS_DEVICE_TYPE and
 * SYSTEMB_ETS_APP_VERSION (default 0x004C, 0xF7B0, 1)
 * are passed to bcu.begin(). The optional SYSTEMB_ETS_HARDWARE_TYPE (6 octets, default empty: not set)
 * is passed to bcu.setHardwareType().
 *
 * Communication objects (1 bit, numbers of the application interface start at 0):
 *  - 0 and 1 receive, their value is sent on object 2 and 3 (echo).
 *
 * UART1 (TX GPIO8, 115200 8N1) prints the identity, the physical address and the load states of the
 * interface objects 1 to 5 at the start and whenever they change, and one line per value received
 * on object 0 or 1.
 *
 * Persistence like rp2350-bcu-types: a MemMapper in the persistent storage at the end of the flash
 * (linker/rp2350_storage.ld) in front of the last sector, which holds the UserEeprom, maps 0x300 bytes
 * behind the UserEeprom range.
 *
 * PIN_RUN blinks slowly while the application runs (after an ETS download), fast otherwise.
 * PIN_PROG is the programming button and LED of the sblib.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/digital_pin.h"
#include "sblib/eibSYSTEMB.h"
#include "sblib/eib/eepromStoreRegion.h"
#include "sblib/io_pin_names.h"
#include "sblib/mem_mapper.h"
#include "sblib/platform.h"
#include "sblib/timeout.h"

#include <cstdio>

#include "pico/stdlib.h"

#if !defined(SYSTEMB_ETS_MANUFACTURER) || !defined(SYSTEMB_ETS_DEVICE_TYPE) || !defined(SYSTEMB_ETS_APP_VERSION)
#   error "SYSTEMB_ETS_MANUFACTURER, SYSTEMB_ETS_DEVICE_TYPE and SYSTEMB_ETS_APP_VERSION must be defined"
#endif

constexpr int MANUFACTURER = SYSTEMB_ETS_MANUFACTURER;
constexpr int DEVICE_TYPE = SYSTEMB_ETS_DEVICE_TYPE;
constexpr int APP_VERSION = SYSTEMB_ETS_APP_VERSION;

#ifdef SYSTEMB_ETS_HARDWARE_TYPE_OCTETS
constexpr uint8_t HARDWARE_TYPE_SIZE = 6; //!< octets of PID_HARDWARE_TYPE
constexpr uint8_t HARDWARE_TYPE[HARDWARE_TYPE_SIZE] = {SYSTEMB_ETS_HARDWARE_TYPE_OCTETS};
#endif

constexpr int OBJ_INPUT1 = 0;  //!< receives, echoed on OBJ_OUTPUT1
constexpr int OBJ_INPUT2 = 1;  //!< receives, echoed on OBJ_OUTPUT2
constexpr int OBJ_OUTPUT1 = 2; //!< sends the value of OBJ_INPUT1
constexpr int OBJ_OUTPUT2 = 3; //!< sends the value of OBJ_INPUT2

constexpr uint32_t FIRST_LOAD_STATE_OBJECT = 1; //!< first interface object whose load state is printed
constexpr uint32_t LOAD_STATE_OBJECT_COUNT = 5; //!< interface objects 1 to 5

// Fields of the physical address: area (4 bit), line (4 bit), device (8 bit)
constexpr unsigned int PHYSICAL_ADDRESS_AREA_Pos = 12;
constexpr unsigned int PHYSICAL_ADDRESS_LINE_Pos = 8;
constexpr unsigned int PHYSICAL_ADDRESS_LINE_Msk = 0x0F;
constexpr unsigned int PHYSICAL_ADDRESS_DEVICE_Msk = 0xFF;

constexpr unsigned int OBJECT_VALUE_Msk = 0x01; //!< the objects are 1 bit objects

SYSTEMB bcu = SYSTEMB();

static Timeout blinkTimeout;
static uint16_t lastAddress = 0;
static uint8_t lastLoadStates[LOAD_STATE_OBJECT_COUNT] = {};

// Persistent storage, defined in linker/rp2350_storage.ld
extern "C" uint8_t __sblib_storage_start[];

constexpr uint32_t MAPPED_SIZE = 0x300; // bytes mapped behind the UserEeprom range

/**
 * @brief Set up a MemMapper in the persistent storage in front of the region of the EepromPageStore.
 */
static void setupMemMapper()
{
    const EepromStoreRegion storeRegion = eepromStoreRegion();
    if (storeRegion.unitCount == 0 || storeRegion.start <= __sblib_storage_start)
    {
        fatalError(); // no room for a MemMapper in front of the region of the EepromPageStore
    }

    const uint32_t base = static_cast<uint32_t>(__sblib_storage_start - FLASH_BASE_ADDRESS);
    static MemMapper memMapper(base, static_cast<uint32_t>(storeRegion.start - __sblib_storage_start));
    bcu.setMemMapper(&memMapper);
    const uint32_t mappedStart = bcu.userEeprom->startAddr() + bcu.userEeprom->size();
    if (memMapper.addRange(mappedStart, MAPPED_SIZE) != MemMapper::Error::Success)
    {
        fatalError();
    }
}

/**
 * @brief Print the physical address on UART1.
 * @param address The physical address.
 */
static void printAddress(const uint16_t address)
{
    std::printf("physical address %u.%u.%u\n", address >> PHYSICAL_ADDRESS_AREA_Pos,
                (address >> PHYSICAL_ADDRESS_LINE_Pos) & PHYSICAL_ADDRESS_LINE_Msk,
                address & PHYSICAL_ADDRESS_DEVICE_Msk);
}

/**
 * @brief Print the load states of the interface objects 1 to 5 on UART1.
 */
static void printLoadStates()
{
    std::printf("load states 1-5: %u %u %u %u %u\n", lastLoadStates[0], lastLoadStates[1], lastLoadStates[2],
                lastLoadStates[3], lastLoadStates[4]);
}

/**
 * @brief Read the load states of the interface objects 1 to 5.
 * @return true if one of them differs from the last read.
 */
static bool updateLoadStates()
{
    bool changed = false;
    for (uint32_t i = 0; i < LOAD_STATE_OBJECT_COUNT; ++i)
    {
        const uint8_t state = bcu.userEeprom->loadState(FIRST_LOAD_STATE_OBJECT + i);
        if (state != lastLoadStates[i])
        {
            lastLoadStates[i] = state;
            changed = true;
        }
    }
    return changed;
}

/**
 * @brief Blink PIN_RUN and print changes of the physical address and of the load states.
 * @param periodMs The blink period in milliseconds.
 */
static void blinkAndReport(const unsigned int periodMs)
{
    if (blinkTimeout.expired())
    {
        digitalWrite(PIN_RUN, !digitalRead(PIN_RUN));
        blinkTimeout.start(periodMs);
    }

    if (bcu.ownAddress() != lastAddress)
    {
        lastAddress = bcu.ownAddress();
        printAddress(lastAddress);
    }

    if (updateLoadStates())
    {
        printLoadStates();
    }
}

/**
 * @brief Send the value of a received object on its echo object.
 * @param input  The received object.
 * @param output The echo object.
 */
static void echo(const int input, const int output)
{
    const unsigned int value = bcu.comObjects->objectRead(input) & OBJECT_VALUE_Msk;
    bcu.comObjects->objectWrite(output, value);
    std::printf("object %d = %u, sent on object %d\n", input, value, output);
}

BcuBase* setup()
{
    stdio_init_all();
    std::printf("rp2350-systemb-ets: sblib %x, mask 0x%04x, manufacturer 0x%04x, device type 0x%04x, version %d\n",
                SBLIB_VERSION, bcu.getMaskVersion(), MANUFACTURER, DEVICE_TYPE, APP_VERSION);

    pinMode(PIN_RUN, OUTPUT);
    bcu.begin(MANUFACTURER, DEVICE_TYPE, APP_VERSION);
#ifdef SYSTEMB_ETS_HARDWARE_TYPE_OCTETS
    bcu.setHardwareType(HARDWARE_TYPE, HARDWARE_TYPE_SIZE);
#endif
    setupMemMapper();

    lastAddress = bcu.ownAddress();
    printAddress(lastAddress);
    updateLoadStates();
    printLoadStates();

    blinkTimeout.start(1);
    return &bcu;
}

void loop()
{
    int objno;
    while ((objno = bcu.comObjects->nextUpdatedObject()) >= 0)
    {
        if (objno == OBJ_INPUT1)
        {
            echo(OBJ_INPUT1, OBJ_OUTPUT1);
        }
        else if (objno == OBJ_INPUT2)
        {
            echo(OBJ_INPUT2, OBJ_OUTPUT2);
        }
    }

    blinkAndReport(1000);
}

void loop_noapp()
{
    blinkAndReport(200);
}
