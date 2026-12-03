/*
 * rp2350-knx-bcu1 - minimal KNX BCU1 device on the RP2350 (sblib RP2350 port).
 *
 * Uses the main() of the sblib: setup() once, then bcu.loop() and loop() or loop_noapp().
 * No communication objects are used, the device only takes part in the KNX management:
 * device info, physical address (programming button PIN_PROG), memory read/write, download.
 *
 * Identity of out8-bcu1 (Jung 2138.10), so its ETS product can be used.
 * PIN_RUN blinks slowly while the application runs (after an ETS download), fast otherwise.
 * UART1 (TX GPIO8, 115200 8N1) prints the start message and the physical address.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/digital_pin.h"
#include "sblib/eibBCU1.h"
#include "sblib/io_pin_names.h"
#include "sblib/timeout.h"

#include <cstdio>

#include "pico/stdlib.h"

constexpr int Manufacturer = 0x04; // Jung
constexpr int DeviceType = 0x2060; // 2138.10, as out8-bcu1
constexpr int AppVersion = 1;

BCU1 bcu = BCU1();

static Timeout blinkTimeout;
static uint16_t lastAddress = 0;

static void blink(const unsigned int periodMs)
{
    if (blinkTimeout.expired())
    {
        digitalWrite(PIN_RUN, !digitalRead(PIN_RUN));
        blinkTimeout.start(periodMs);
    }

    if (bcu.ownAddress() != lastAddress)
    {
        lastAddress = bcu.ownAddress();
        std::printf("physical address %u.%u.%u\n", lastAddress >> 12, (lastAddress >> 8) & 0x0f, lastAddress & 0xff);
    }
}

BcuBase* setup()
{
    stdio_init_all();
    std::printf("rp2350-knx-bcu1: sblib %x, manufacturer 0x%02x, device type 0x%04x, version %d\n", SBLIB_VERSION,
                Manufacturer, DeviceType, AppVersion);

    pinMode(PIN_RUN, OUTPUT);
    bcu.begin(Manufacturer, DeviceType, AppVersion);
    blinkTimeout.start(1);
    return &bcu;
}

void loop()
{
    blink(1000);
}

void loop_noapp()
{
    blink(200);
}
