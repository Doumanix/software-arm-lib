/*
 * A bus voltage failure during a flush of the user memory from BcuDefault::loop()
 *
 * The flush from loop() pauses the bus (Bus::pause() leaves it in INIT, without match and capture interrupt) and
 * notifies the application. A failure of the bus voltage in between stops the BCU from the ADC interrupt with
 * BcuBase::stopImmediately(). It must neither wait for the paused bus nor let the flush start the bus again.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"

#include <flush_pause.h>
#include <sblib/eib/bcu_default.h>
#include <sblib/eib/bus.h>
#include <sblib/timer.h>
#include <sblib/usr_callback.h>
#include <wait_hook.h>

#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using F = Mask0701Fixture;
using namespace mask07xx;

namespace
{
    /** UserEeprom::modified(true) defers the flush from loop() by 50 ms (UserEeprom::modified), one more to be due */
    constexpr uint32_t FLUSH_DELAY_MS = 51;

    /**
     * Waits until the test gives up. Bus::pause() checks canPause() before its first WFI (bus.cpp:238, the WFI at
     * :252), a pausable bus returns without any. Every further wait needs a bus interrupt the host doesn't emulate,
     * so one wait already means waiting forever; eight show it's the loop of pause().
     */
    constexpr unsigned int WAIT_LIMIT = 8;

    /** NVIC bit of the bus timer: the BCU uses timer16_1 (bcu_base.cpp:39), core_cm0.h:536 sets bit IRQn & 0x1f */
    constexpr uint32_t BUS_TIMER_IRQ = 1u << (TIMER_16_1_IRQn & 0x1f);

    /** A data byte of the user EEPROM (as in test_mask0701_store.cpp:157), the test writes it to see what persists */
    constexpr uint32_t TEST_ADDRESS = F::USER_EEPROM_FIRST + 0x22;
    constexpr uint8_t FLUSHED_VALUE = 0x5A;   //!< written before the failure, the interrupted flush writes it
    constexpr uint8_t UNFLUSHED_VALUE = 0xA5; //!< written while the bus is stopped, no flush follows

    /**
     * Lets the write delay pass. The emulated SPI chip sets millis() to its own clock (mask0701_fixture.cpp:90), its
     * write cycle of the Memory_Write ends then too.
     */
    void letFlushDelayPass()
    {
        setMillis(millis() + FLUSH_DELAY_MS);
        if (F::spiBackend())
        {
            F::spiChip().timeNs = static_cast<uint64_t>(millis()) * 1'000'000;
        }
    }

    /** Lets the host test pause the bus in BcuDefault::flushUserMemory() like the device does */
    class FlushPause
    {
    public:
        FlushPause()
        {
            testFlushPauseEnabled = true;
        }
        ~FlushPause()
        {
            testFlushPauseEnabled = false;
        }
        FlushPause(const FlushPause&) = delete;
        FlushPause& operator=(const FlushPause&) = delete;
    };

    /** Thrown by the wait hook at @ref WAIT_LIMIT, it ends a wait of the bus */
    struct WaitLimitReached
    {
    };

    /**
     * Stands in for the application: its notification of the flush from loop() is the place where the ADC interrupt
     * of a failing bus voltage saves the application data and stops the BCU.
     */
    class BusVoltageFailure final : public UsrCallback
    {
    public:
        explicit BusVoltageFailure(BcuDefault& bcu)
            : bcu(bcu)
        {
        }

        void Notify(const UsrCallbackType reason) override
        {
            if (reason != UsrCallbackType::flash)
            {
                return;
            }
            // flushUserMemory() notifies after its pause, before it writes and resumes
            outerPauseEntered = (bcu.bus->state == Bus::INIT);
            WaitHook limit([this](bool)
            {
                waits++;
                if (waits == WAIT_LIMIT)
                {
                    throw WaitLimitReached{};
                }
                return false;
            });
            bcu.stopImmediately();
            shutdownReturned = true;
        }

        unsigned int waits = 0;
        bool outerPauseEntered = false;
        bool shutdownReturned = false;

    private:
        BcuDefault& bcu;
    };

    /** True if the bus timer has a source of its interrupt: a capture or a timeout */
    bool busInterruptSource(const Bus& bus)
    {
        const bool capture = (bus.timer.captureMode(bus.captureChannel) & INTERRUPT) != 0;
        const bool timeout = (bus.timer.matchMode(bus.timeChannel) & INTERRUPT) != 0;
        return capture || timeout;
    }
} // namespace

TEST_CASE("Bus voltage failure during the flush from loop: the bus stops until begin()", "[bus][pause-shutdown][no_eeprom_pointer]")
{
    F f(std::vector<F::Range>{});
    startBus(f);
    Bus& bus = *f.bcu->bus;
    REQUIRE(bus.state == Bus::IDLE);
    LPC_TMR16B1->IR = 0; // the register of the host stays set after the interrupt of startBus()

    f.memoryWrite(TEST_ADDRESS, {FLUSHED_VALUE});
    f.bcu->userEeprom->modified(true); // the SPI backend writes at once, the flush from loop() comes anyway
    letFlushDelayPass();
    REQUIRE(f.bcu->userEeprom->writeDelayElapsed());

    BusVoltageFailure failure(*f.bcu);
    f.bcu->usrCallback = &failure;
    const FlushPause pause;
    bool limitReached = false;
    try
    {
        f.bcu->loop();
    }
    catch (const WaitLimitReached&)
    {
        limitReached = true;
    }
    f.bcu->usrCallback = nullptr;

    REQUIRE(failure.outerPauseEntered);
    REQUIRE_FALSE(limitReached);
    CHECK(failure.shutdownReturned);
    CHECK(failure.waits == 0);

    // The interrupted flush ends and writes, its resume() leaves the bus stopped
    CHECK(F::flashByte(TEST_ADDRESS) == FLUSHED_VALUE);
    CHECK_FALSE(f.bcu->userEeprom->isModified());
    CHECK(bus.state == Bus::INIT);
    CHECK_FALSE(busInterruptSource(bus));

    // Until begin(), loop() neither flushes a later change nor starts the bus
    f.memoryWrite(TEST_ADDRESS, {UNFLUSHED_VALUE});
    letFlushDelayPass();
    f.bcu->loop();
    if (F::spiBackend())
    {
        CHECK(F::flashByte(TEST_ADDRESS) == UNFLUSHED_VALUE); // every write reaches the chip right away
    }
    else
    {
        CHECK(F::flashByte(TEST_ADDRESS) == FLUSHED_VALUE); // lost on the power loss that follows
    }
    CHECK_FALSE(busInterruptSource(bus));

    // The return of the bus voltage starts the bus again
    NVIC->ISER[0] = 0;
    f.bcu->begin(F::MANUFACTURER, F::DEVICE_TYPE, F::VERSION);
    CHECK(bus.state == Bus::INIT);
    CHECK(busInterruptSource(bus));
    CHECK((NVIC->ISER[0] & BUS_TIMER_IRQ) != 0);
}

TEST_CASE("Bus::stopImmediately() discards a telegram being sent and the pending interrupt", "[bus][pause-shutdown][no_eeprom_pointer]")
{
    F f(std::vector<F::Range>{});
    startBus(f);
    Bus& bus = *f.bcu->bus;
    Data telegram = groupTelegram(F::GROUP_ADDRESS_1, APCI_GROUP_VALUE_WRITE_PDU, 0x12, 0x34, 0);
    telegram.push_back(0); // room for the checksum (bus.h, sendTelegram())
    bus.sendTelegram(telegram.data(), static_cast<uint16_t>(telegram.size() - 1));
    REQUIRE_FALSE(sending(f).empty());
    bus.state = Bus::SEND_BITS_OF_BYTE; // in the middle of the telegram
    bus.sendAck = SB_BUS_ACK;           // and an acknowledge to send after it
    LPC_TMR16B1->IR = 0;
    NVIC->ICER[0] = 0;
    NVIC->ICPR[0] = 0;

    bus.stopImmediately();

    CHECK_FALSE(bus.sendingFrame());
    CHECK(bus.state == Bus::INIT);
    CHECK(LPC_TMR16B1->IR == 0xff); // resetFlags() writes 1 to every flag, which clears it on the device
    CHECK((NVIC->ICER[0] & BUS_TIMER_IRQ) != 0);
    CHECK((NVIC->ICPR[0] & BUS_TIMER_IRQ) != 0);
    CHECK(bus.timer.match(bus.pwmChannel) == 0xffff); // no further pulse
    CHECK_FALSE(busInterruptSource(bus));

    // A later pause() doesn't wait for the stopped bus
    WaitHook limit([](bool) -> bool
    {
        throw WaitLimitReached{};
    });
    CHECK_NOTHROW(bus.pause(true));
}
