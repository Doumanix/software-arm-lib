/*
 *  bcu_base.cpp
 *
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sblib/eib/bcu_base.h"
#include "sblib/interrupt.h"
#include "sblib/digital_pin.h"
#include "sblib/io_pin_names.h"
#include "sblib/eib/knx_lpdu.h"
#include "sblib/eib/knx_npdu.h"
#include "sblib/eib/bcu_const.h"
#include "sblib/bits.h"
#include "sblib/eib/callback_bcu.h"

#if defined(SBLIB_PLATFORM_RP2350)
#   include "sblib/timer.h"
#   ifndef PROG_PIN_SETTLE_TIME_US
// Wait time in microseconds between switching the programming pin to input and reading it.
// A board header may define its own value.
// The pull-up charges the wiring of pin, LED and button from LOW: t = RPU * C * ln(IOVDD / (IOVDD - VIH)).
// RP2350 datasheet, 14.9.4 Table 1683 (IOVDD 3.3 V): RPU at most 86 kOhm, VIH 2 V, so t is 80 us per nF and
// 20 us cover up to 250 pF. Assumed for the wiring: at most 100 pF (8 us).
#      define PROG_PIN_SETTLE_TIME_US 20
#   endif
#endif

static Bus* timerBusObj;
// The interrupt handler for the EIB bus access object
BUS_TIMER_INTERRUPT_HANDLER(TIMER16_1_IRQHandler, (*timerBusObj))

#if defined(INCLUDE_SERIAL)
#   include <sblib/serial.h>
#endif

BcuBase::BcuBase(UserRam* userRam, AddrTables* addrTables) :
    TLayer4(TelegramBufferSize),
    bus(new Bus(addrTables, timer16_1, PIN_EIB_RX, PIN_EIB_TX, CAP0, TIMER_MATCH_MAT0,
        new CallbackBcu(this))),
    progPin(PIN_PROG),
    userRam(userRam),
    addrTables(addrTables),
    comObjects(nullptr),
    restartType(RestartType::None),
    restartSendDisconnect(false),
    restartTimeout(Timeout())
{
    timerBusObj = bus;
    setFatalErrorPin(progPin);
}

void BcuBase::_begin()
{
#ifndef ROUTER
    if (ownAddress() == PHY_ADDR_BROADCAST) // 0.0.0 is not allowed for normal devices, only routers
    {
        setOwnAddress(PHY_ADDR_DEFAULT); //set default address 15.15.255
    }
#endif

    TLayer4::_begin();
    setBootloaderNewPhysicalAddress(ownAddress());
    bus->begin(ownAddress());
    progButtonDebouncer.init(1);
#if defined(INCLUDE_SERIAL)
    serial.println("bootLoaderDescriptor address: 0x", reinterpret_cast<uintptr_t>(debugOnlyBootloaderDescriptor()), HEX);
#endif
}

void BcuBase::loop()
{
    bus->loop();
    TLayer4::loop();

    // We want to process a received telegram only if there is nothing to send because:
    //
    //     1) Processing the telegram can cause a response telegram, e.g. a T_ACK in
    //        connection-oriented Transport Layer messages, and we need to have an empty
    //        buffer to be able to store and send such responses.
    //
    //     2) When debugging, it's crucial to only stop in safe states, i.e. only when
    //        there is nothing to send, not even an acknowledge frame. Otherwise, the
    //        Bus timer is configured to pull the bus low (send a 0 bit) for some time
    //        and the MCU continues timer operation, even when a breakpoint is active.
    //
    if (bus->telegramReceived() && !bus->sendingFrame() && (layerStatus() & BCU_STATUS_TRANSPORT_LAYER))
    {
        processTelegram(bus->telegram, bus->telegramLen); // if processed successfully, received telegram will be discarded by processTelegram()
    }

    if (progPin)
    {
        // Detect the falling edge of pressing the prog button
        pinMode(progPin, INPUT | PULL_UP);
#if defined(SBLIB_PLATFORM_RP2350)
        // The pin was an output driving the LED; with programming mode on it was LOW. The RP2350
        // reads the pin right after switching, before the pull-up has charged the LED/button
        // wiring, and would always see a pressed button. Let the level settle first.
        delayMicroseconds(PROG_PIN_SETTLE_TIME_US);
#endif
        int oldValue = progButtonDebouncer.value();
        if (!progButtonDebouncer.debounce(digitalRead(progPin), 50) && oldValue)
        {
            layerStatus() ^= BCU_STATUS_PARITY | BCU_STATUS_PROGRAMMING_MODE; // toggle programming mode and parity bit
        }
        pinMode(progPin, OUTPUT);
        digitalWrite(progPin, !programmingMode());
    }

    // Rest of this function is only relevant if currently able to send another telegram.
    if (bus->sendingFrame())
    {
        return;
    }

    if (restartType != RestartType::None)
    {
        // The T_ACK of the request can end after TLayer4::loop() above has looked at it. The response to the
        // request then still waits in its buffer, and disconnect() below would discard it. Send it first.
        TLayer4::loop();
        if (bus->sendingFrame())
        {
            return;
        }

        // Tests require inspection of the sent telegram before calling softSystemReset().
        // So instead of calling the method after disconnect() in the same loop iteration,
        // let's defer that to the next iteration by moving it to an otherwise unneeded
        // else block.
        // KNX spec v2.1 chapter 3/5/2 sections 3.7.1.1 p.63 and 3.7.3 p. 72 say the
        // Management Server should send a T_DISCONNECT and the Management Client must send
        // one as well. So send one out immediately, and stay around for a bit to receive
        // one from the client and ACK it.
        // The T_DISCONNECT messages might also be sent in different order, i.e. we might
        // receive one from the Management Client before we even get the change to send
        // one. In such a case we need to send it anyway. Therefore, don't check the current
        // connection status, but the one when we processed the restart request.
        // Although the spec clearly says that clients should ignore T_DISCONNECT messages
        // as well as errors, calimero warns about "negative confirmation" frames if we
        // don't ACK it. So be nice and try to avoid these warnings.
        if (restartSendDisconnect)
        {
            disconnect();
            restartSendDisconnect = false;
        }
        else if (restartTimeout.expired())
        {
            softSystemReset();
        }
    }
}

bool BcuBase::setProgrammingMode(const bool newMode)
{
    if (!progPin)
    {
        return false;
    }

    if (newMode != programmingMode())
    {
        layerStatus() ^= BCU_STATUS_PARITY | BCU_STATUS_PROGRAMMING_MODE; // toggle programming mode and parity bit
    }
    pinMode(progPin, OUTPUT);
    digitalWrite(progPin, !programmingMode());
    return true;
}

bool BcuBase::processApci(const ApciCommand apciCmd, unsigned char* telegram, const TelegramLength telLength,
                          uint8_t* sendBuffer)
{
    switch (apciCmd)
    {
        case APCI_BASIC_RESTART_PDU:
            scheduleRestart(RestartType::Basic);
            return false;
        default:
            return TLayer4::processApci(apciCmd, telegram, telLength, sendBuffer);
    }
}

bool BcuBase::handleIndividualAddressBroadcast(const ApciCommand apciCmd, const uint8_t* telegram,
                                               const TelegramLength telLength)
{
    // telLength includes the checksum. The octets behind a frame shorter than its length field are left over from an
    // earlier telegram, so the frame is ignored.
    if (telegramSize(telegram) + LPDU_CHECKSUM_LENGTH > telLength)
    {
        return false;
    }

    // The services have a minimum length (KNX 03_03_07 v02.01.01 3.2.2 Figure 9, 3.2.3 Figure 10), as in
    // SystemBServices::processBroadcast()
    const uint8_t apduLength = telegramApduLength(telegram);
    switch (apciCmd)
    {
        case APCI_INDIVIDUAL_ADDRESS_WRITE_PDU:
            if (apduLength < APCI_INDIVIDUAL_ADDRESS_WRITE_APDU_LENGTH)
            {
                return false;
            }
            setOwnAddress(makeWord(telegram[telegramTpciIndex(telegram) + 2],
                                   telegram[telegramTpciIndex(telegram) + 3]));
            break;

        case APCI_INDIVIDUAL_ADDRESS_READ_PDU:
            if (apduLength < APCI_INDIVIDUAL_ADDRESS_READ_APDU_LENGTH)
            {
                return false;
            }
            sendApciIndividualAddressReadResponse();
            break;

        default:
            return false;
    }
    return true;
}

void BcuBase::sendApciIndividualAddressReadResponse()
{
    const auto sendBuffer = acquireSendBuffer();
    initLpdu(sendBuffer, PRIORITY_SYSTEM, false, FRAME_STANDARD);
    // 1+2 contain the sender address, which is set by bus.sendTelegram()
    setDestinationAddress(sendBuffer, 0x0000); // Zero target address, it's a broadcast
    telegramSetGroupApduLength(sendBuffer, 1);
    setApciCommand(sendBuffer, APCI_INDIVIDUAL_ADDRESS_RESPONSE_PDU, 0);
    sendPreparedTelegram();
}

void BcuBase::end()
{
    enabled = false;
    bus->end();
}

void BcuBase::stopImmediately()
{
    enabled = false;
    bus->stopImmediately();
}

bool BcuBase::programmingMode()
{
    return (layerStatus() & BCU_STATUS_PROGRAMMING_MODE) == BCU_STATUS_PROGRAMMING_MODE;
}

void BcuBase::discardReceivedTelegram()
{
    bus->discardReceivedTelegram();
}

void BcuBase::send(unsigned char* telegram, const unsigned short length)
{
    bus->sendTelegram(telegram, length);
}

void BcuBase::scheduleRestart(const RestartType type)
{
    restartType = type;
    restartSendDisconnect = directConnection();
    restartTimeout.start(250);
}

void BcuBase::softSystemReset()
{
    bus->end();

    if (restartType == RestartType::MasterIntoBootloader)
    {
        initBootloaderDescriptor(BootState::BootLoader , ownAddress(), progPin, 0xDEAD, 0xBEEF);
        disableInterruptsAndSetLegacyMagicWord(); // Needed for legacy bootloader
    }

    NVIC_SystemReset();
}

void BcuBase::setProgPin(const int prgPin)
{
    progPin = prgPin;
    setFatalErrorPin(progPin);
    setBootloaderNewProgrammingPin(progPin);
}

void BcuBase::setOwnAddress(const uint16_t addr)
{
    bus->setOwnAddress(addr);
    setBootloaderNewPhysicalAddress(addr);
    TLayer4::setOwnAddress(addr);
}
