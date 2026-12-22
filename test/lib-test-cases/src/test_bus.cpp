/**
 * Bus under test on the emulated KNX TP1 line, see test_bus.h.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "test_bus.h"

#include <sblib/io_pin_names.h>
#include <sblib/timer.h>

namespace
{
    // After Bus::begin() the bus waits for 50 bit times of idle line (KNX 03_02_02 v01.03.03 2.3.1, p. 32), the
    // line runs a few bit times longer
    constexpr uint64_t STARTUP_MARGIN_BIT_TIMES = 10;
    constexpr uint64_t STARTUP_TIME =
            (KnxTp1Line::IDLE_BIT_TIMES + STARTUP_MARGIN_BIT_TIMES) * KnxTp1Line::TP1_BIT_TIME;
}

void BusTestCallback::finishedSendingTelegram(const bool successful)
{
    finishedCount++;
    lastSuccessful = successful;
}

uint8_t BusTestCallback::getLayerStatus() const
{
    return layerStatus;
}

BusOnLine::BusOnLine(const uint16_t ownAddress, const uint8_t layerStatus) :
    bus(nullptr, timer16_1, PIN_EIB_RX, PIN_EIB_TX, CAP0, TIMER_MATCH_MAT0, &callback),
    line(bus)
{
    callback.layerStatus = layerStatus;
    bus.begin(ownAddress);
    line.run(STARTUP_TIME);
    // Bus::begin() connects the bus output to the line only after its first PWM cycle
    line.clearSentCharacters();
}

BusOnLine::~BusOnLine()
{
    digitalWrite(PIN_EIB_RX, rxPinFound);
    _LPC_TMR16B1 = timerFound;
}
