/*
 *  test_bus_extra.cpp - Host tests of the further buses of a device (CMake option SBLIB_BUS_COUNT,
 *                       sblib/src/rp2350/bus_extra.cpp): bus 0 of startBus() and one or two further buses on lines of
 *                       their own, each a Bus of the library on the timer emulation, the PIO and DMA model and a line
 *                       model of the simulation. Built with SBLIB_BUS_COUNT 2 and 3.
 *
 *  The simulation runs the state machines as behaviour models and the DMA channels as far as the emulation uses them
 *  (pico_sim.h, "Limits of the model"); the timing of interrupts on the chip, which share the core, is not modelled
 *  (code takes no time). That needs the hardware run.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "bus_test_support.h"

#include "sblib/digital_pin.h"
#include "sblib/eib/bus.h"
#include "sblib/extra_bus.h"
#include "sblib/io_pin_names.h"

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <vector>

#include <hardware/dma.h>
#include <hardware/irq.h>
#include <hardware/pio.h>
#include <hardware/timer.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace bustest;

namespace
{
    // The pins of the further lines, proposal for the W5500-EVB-Pico2: line B RX 1 / TX 0, line C RX 3 / TX 2
    constexpr uint32_t LINE_B_RX = GPIO1;
    constexpr uint32_t LINE_B_TX = GPIO0;
    constexpr uint32_t LINE_C_RX = GPIO3;
    constexpr uint32_t LINE_C_TX = GPIO2;
    constexpr uint16_t LINE_B_ADDRESS = 0x1201; // 1.2.1
    constexpr uint16_t LINE_C_ADDRESS = 0x1301; // 1.3.1
    constexpr uint32_t ECHO_DELAY_US = 2;       // as startBus()

    // KNX 03_02_02 v01.03.03 2.2.7, Figure 37, p. 32: short acknowledgement ACK
    constexpr uint8_t ACK_CHAR = 0xCC;

    // RP2350 datasheet, 12.6 PIO: 4 state machines and 32 instruction words per PIO block; 11.4 TIMER: 4 alarms.
    constexpr uint STATE_MACHINES_PER_PIO = 4;
    constexpr uint32_t PIO_INSTRUCTION_WORDS = 32;
    constexpr uint ALARMS = 4;
    constexpr uint DMA_CHANNELS = 16;
    // State machines and DMA channels of a bus: TX and RX state machine, drain and stamp channel of the RX edges
    constexpr uint STATE_MACHINES_PER_BUS = 2;
    constexpr uint DMA_CHANNELS_PER_BUS = 2;

    constexpr uint64_t FRAME_RUN_US = 40000;      // a standard frame and its acknowledge with room
    constexpr uint64_t HALF_BIT_US = BitTime / 2; // the start of the frame on another line shifted by half a bit

    // The bus couplers of the further lines give RX as the one of bus 0 (RX_INVERTED of bus_test_support.h)
    constexpr RxPolarity lineRxPolarity()
    {
        if (RX_INVERTED)
        {
            return RxPolarity::Inverted;
        }
        return RxPolarity::Normal;
    }

    ExtraBusTimer timerLineB(TIMER_BUS1, pio0, LINE_B_RX, LINE_B_TX, lineRxPolarity());
#if SBLIB_BUS_COUNT > 2
    ExtraBusTimer timerLineC(TIMER_BUS2, pio1, LINE_C_RX, LINE_C_TX, lineRxPolarity());
#endif

    // A further bus with the hardware of its line
    struct LineHardware
    {
        ExtraBusTimer* timer;
        PIO pio;
        uint32_t rxPin;
        uint32_t txPin;
        uint16_t address;
    };

    const LineHardware LINES[] = {
            {&timerLineB, pio0, LINE_B_RX, LINE_B_TX, LINE_B_ADDRESS},
#if SBLIB_BUS_COUNT > 2
            {&timerLineC, pio1, LINE_C_RX, LINE_C_TX, LINE_C_ADDRESS},
#endif
    };
    constexpr size_t EXTRA_LINES = SBLIB_BUS_COUNT - 1;
    static_assert(sizeof(LINES) / sizeof(LINES[0]) == EXTRA_LINES, "one line per further bus");

    TestAddrTables extraTables[EXTRA_LINES];
    TestCallback extraCallbacks[EXTRA_LINES];
    std::unique_ptr<TestBus> extraBuses[EXTRA_LINES];
    uint simLines[EXTRA_LINES] = {};

    /** Fresh simulation with bus 0 (startBus()) and the further buses, each on its line, all idle */
    void startBuses()
    {
        // The state of the further buses of the last test (startBus() ends the four timers of the LPC11xx)
        for (const LineHardware& line: LINES)
        {
            line.timer->end();
        }
        startBus(ECHO_DELAY_US);
        for (size_t n = 0; n < EXTRA_LINES; ++n)
        {
            simLines[n] = sim::connectLine(LINES[n].txPin, LINES[n].rxPin, ECHO_DELAY_US);
            if (RX_INVERTED)
            {
                sim::invertLineRx(simLines[n]);
            }
            extraCallbacks[n] = TestCallback{};
            extraBuses[n] = std::make_unique<TestBus>(&extraTables[n], *LINES[n].timer, LINES[n].rxPin, LINES[n].txPin,
                                                      CAP0, TIMER_MATCH_MAT0, &extraCallbacks[n]);
            extraBuses[n]->begin(LINES[n].address);
        }
        sim::advance(BUS_IDLE_US);
    }

    /** The group telegram of groupWrite() as the bus with the address @p source sends it, with checksum */
    std::vector<uint8_t> sentBy(const std::vector<uint8_t>& telegram, const uint16_t source)
    {
        std::vector<uint8_t> expected = telegram;
        expected[SOURCE_HIGH_OCTET] = static_cast<uint8_t>(source >> 8);
        expected[SOURCE_LOW_OCTET] = static_cast<uint8_t>(source & 0xff);
        return withChecksum(expected);
    }

    /** The acknowledge of a frame whose last character started at @p lastCharUs: ACK in its slot */
    void checkAcknowledge(const std::vector<SentChar>& chars, const uint64_t lastCharUs)
    {
        REQUIRE(chars.size() == 1);
        CHECK(chars[0].value == ACK_CHAR);
        const int64_t delayUs = static_cast<int64_t>(chars[0].startUs - endOfStopBit(lastCharUs));
        CHECK(std::llabs(delayUs - static_cast<int64_t>(AckDelayUs)) <= AckSlotToleranceUs);
    }

    /** Number of claimed state machines of @p pio */
    uint claimedStateMachines(const PIO pio)
    {
        uint count = 0;
        for (uint sm = 0; sm < STATE_MACHINES_PER_PIO; ++sm)
        {
            if (sim::pioSmClaimed(pio, sm))
            {
                ++count;
            }
        }
        return count;
    }

    /** The enabled state machine of @p pio with the input pin @p inPin (RX) or the output pin @p outPin (TX), or -1 */
    int stateMachineWith(const PIO pio, const bool input, const uint32_t pin)
    {
        for (uint sm = 0; sm < STATE_MACHINES_PER_PIO; ++sm)
        {
            if (!sim::pioSmClaimed(pio, sm) || !sim::pioSmEnabled(pio, sm))
            {
                continue;
            }
            uint smPin = sim::pioSmOutPin(pio, sm);
            if (input)
            {
                smPin = sim::pioSmInPin(pio, sm);
            }
            if (smPin == pin)
            {
                return static_cast<int>(sm);
            }
        }
        return -1;
    }

    /** Number of claimed DMA channels, and of those with the interrupt 0 or 1 enabled */
    struct DmaUse
    {
        uint claimed = 0;
        uint irq0 = 0;
        uint irq1 = 0;
    };

    DmaUse dmaUse()
    {
        DmaUse use;
        for (uint ch = 0; ch < DMA_CHANNELS; ++ch)
        {
            if (!sim::dmaChannelClaimed(ch))
            {
                continue;
            }
            ++use.claimed;
            if (sim::dmaChannelIrq0Enabled(ch))
            {
                ++use.irq0;
            }
            if (sim::dmaChannelIrq1Enabled(ch))
            {
                ++use.irq1;
            }
        }
        return use;
    }

    /** A DMA channel paced by the RX FIFO @p sm of @p rxDreqBase (DREQ_PIOx_RX0) exists */
    bool drainChannelOf(const uint rxDreqBase, const int sm)
    {
        for (uint ch = 0; ch < DMA_CHANNELS; ++ch)
        {
            if (sim::dmaChannelClaimed(ch) && sim::dmaChannelDreq(ch) == rxDreqBase + static_cast<uint>(sm))
            {
                return true;
            }
        }
        return false;
    }

} // namespace

BUS_TIMER_INTERRUPT_HANDLER(TIMER_BUS1_IRQHandler, (*extraBuses[0]))
#if SBLIB_BUS_COUNT > 2
BUS_TIMER_INTERRUPT_HANDLER(TIMER_BUS2_IRQHandler, (*extraBuses[1]))
#endif

TEST_CASE("several buses: each bus sends its frame on its own line, also at the same time", "[rp2350][bus][extra]")
{
    startBuses();
    std::vector<uint8_t> buffer0 = groupWrite();
    buffer0.resize(TelegramBufferSize);
    std::vector<uint8_t> buffers[EXTRA_LINES];
    for (size_t n = 0; n < EXTRA_LINES; ++n)
    {
        buffers[n] = groupWrite();
        buffers[n].resize(TelegramBufferSize);
    }

    SECTION("a further bus alone: nothing on line 0")
    {
        extraBuses[0]->sendTelegram(buffers[0].data(), static_cast<uint16_t>(groupWrite().size()));
        sim::advance(FRAME_RUN_US);
        checkFrame(decodeTx(LINES[0].txPin), 0, sentBy(groupWrite(), LINES[0].address));
        CHECK(decodeTx(PIN_EIB_TX).empty());
    }

    SECTION("bus 0 alone: nothing on the further lines")
    {
        bus->sendTelegram(buffer0.data(), static_cast<uint16_t>(groupWrite().size()));
        sim::advance(FRAME_RUN_US);
        checkFrame(decodeTx(PIN_EIB_TX), 0, sentBy(groupWrite(), OwnAddress));
        for (const LineHardware& line: LINES)
        {
            CHECK(decodeTx(line.txPin).empty());
        }
    }

    SECTION("all buses at the same time: every frame with the timing of the specification")
    {
        bus->sendTelegram(buffer0.data(), static_cast<uint16_t>(groupWrite().size()));
        for (size_t n = 0; n < EXTRA_LINES; ++n)
        {
            extraBuses[n]->sendTelegram(buffers[n].data(), static_cast<uint16_t>(groupWrite().size()));
        }
        sim::advance(FRAME_RUN_US);
        // checkFrame(): pulse width 35 us, bit raster of 104 us, 13 bit times + 1 us per character (KNX 03_02_02)
        checkFrame(decodeTx(PIN_EIB_TX), 0, sentBy(groupWrite(), OwnAddress));
        for (const LineHardware& line: LINES)
        {
            INFO("line of the address " << line.address);
            checkFrame(decodeTx(line.txPin), 0, sentBy(groupWrite(), line.address));
        }
    }
}

TEST_CASE("several buses: a frame on a further line reaches only its bus", "[rp2350][bus][extra]")
{
    startBuses();
    const std::vector<uint8_t> frame = remoteGroupWrite(1);
    const uint64_t startUs = sim::now() + REMOTE_START_DELAY_US;
    remoteSend(simLines[0], startUs, frame);
    sim::advance(FRAME_RUN_US);

    REQUIRE(extraBuses[0]->telegramReceived());
    REQUIRE(extraBuses[0]->telegramLen == frame.size());
    CHECK(std::vector<uint8_t>(extraBuses[0]->telegram, extraBuses[0]->telegram + extraBuses[0]->telegramLen) == frame);
    checkAcknowledge(decodeTx(LINES[0].txPin), startUs + (frame.size() - 1) * RemoteCharUs);

    CHECK_FALSE(bus->telegramReceived());
    CHECK(decodeTx(PIN_EIB_TX).empty());
    for (size_t n = 1; n < EXTRA_LINES; ++n)
    {
        CHECK_FALSE(extraBuses[n]->telegramReceived());
        CHECK(decodeTx(LINES[n].txPin).empty());
    }
}

TEST_CASE("several buses: frames on all lines at the same time are all received and acknowledged",
          "[rp2350][bus][extra]")
{
    startBuses();
    const uint64_t shiftUs = GENERATE(as<uint64_t>{}, 0, HALF_BIT_US);
    INFO("start of the frames on the further lines " << shiftUs << " us after line 0");
    const uint64_t startUs = sim::now() + REMOTE_START_DELAY_US;
    const std::vector<uint8_t> frame0 = remoteGroupWrite(0);
    remoteSend(startUs, frame0);
    std::vector<std::vector<uint8_t>> frames;
    for (size_t n = 0; n < EXTRA_LINES; ++n)
    {
        frames.push_back(remoteGroupWrite(static_cast<uint8_t>(n + 1)));
        remoteSend(simLines[n], startUs + shiftUs, frames[n]);
    }
    sim::advance(FRAME_RUN_US);

    REQUIRE(bus->telegramReceived());
    CHECK(std::vector<uint8_t>(bus->telegram, bus->telegram + bus->telegramLen) == frame0);
    checkAcknowledge(decodeTx(PIN_EIB_TX), startUs + (frame0.size() - 1) * RemoteCharUs);
    for (size_t n = 0; n < EXTRA_LINES; ++n)
    {
        INFO("line of the address " << LINES[n].address);
        REQUIRE(extraBuses[n]->telegramReceived());
        CHECK(std::vector<uint8_t>(extraBuses[n]->telegram, extraBuses[n]->telegram + extraBuses[n]->telegramLen) ==
              frames[n]);
        checkAcknowledge(decodeTx(LINES[n].txPin), startUs + shiftUs + (frames[n].size() - 1) * RemoteCharUs);
    }
}

TEST_CASE("several buses: state machines, DMA channels, interrupts and alarms of each bus", "[rp2350][bus][extra]")
{
    startBuses();

    // Bus 0 and bus 1 in PIO0: four state machines, the programs once (bus 1 runs the ones of bus 0)
    CHECK(claimedStateMachines(pio0) == 2 * STATE_MACHINES_PER_BUS);
    const uint32_t wordsOfBothBuses = sim::pioProgramWordsUsed(pio0);
    CHECK(wordsOfBothBuses <= PIO_INSTRUCTION_WORDS);
    const uint rxDreqBases[] = {DREQ_PIO0_RX0, DREQ_PIO1_RX0, DREQ_PIO2_RX0};
    for (const LineHardware& line: LINES)
    {
        INFO("line of the address " << line.address);
        const int txSm = stateMachineWith(line.pio, false, line.txPin);
        const int rxSm = stateMachineWith(line.pio, true, line.rxPin);
        CHECK(txSm >= 0);
        REQUIRE(rxSm >= 0);
        CHECK(drainChannelOf(rxDreqBases[pio_get_index(line.pio)], rxSm));
    }
#if SBLIB_BUS_COUNT > 2
    // Bus 2 in PIO1 (PIO0 is full): its own copy of the same programs
    CHECK(claimedStateMachines(pio1) == STATE_MACHINES_PER_BUS);
    CHECK(sim::pioProgramWordsUsed(pio1) == wordsOfBothBuses);
#endif

    // Two DMA channels per bus; the stamp channels of all buses raise DMA_IRQ_0 with one handler, DMA_IRQ_1 stays free
    const DmaUse use = dmaUse();
    CHECK(use.claimed == SBLIB_BUS_COUNT * DMA_CHANNELS_PER_BUS);
    CHECK(use.irq0 == SBLIB_BUS_COUNT);
    CHECK(use.irq1 == 0);
    CHECK(sim::irqHandler(DMA_IRQ_0) != nullptr);
    CHECK(irq_is_enabled(DMA_IRQ_0));
    CHECK(sim::irqHandler(DMA_IRQ_1) == nullptr);
    CHECK_FALSE(irq_is_enabled(DMA_IRQ_1));

    // One alarm per bus timer; the default alarm pool of the SDK holds one more
    const int freeAlarm = hardware_alarm_claim_unused(false);
    if (SBLIB_BUS_COUNT + 1 < ALARMS)
    {
        CHECK(freeAlarm >= 0);
    }
    else
    {
        CHECK(freeAlarm < 0);
    }

    // Without bus 1 the programs of bus 0 alone: as many words as with both buses
    timerLineB.end();
    CHECK(sim::pioProgramWordsUsed(pio0) == wordsOfBothBuses);
}

TEST_CASE("several buses: the end of a further bus releases its hardware, the other buses go on",
          "[rp2350][bus][extra]")
{
    startBuses();
    const DmaUse before = dmaUse();
    const uint32_t wordsBefore = sim::pioProgramWordsUsed(pio0);
    timerLineB.end();

    CHECK(claimedStateMachines(pio0) == STATE_MACHINES_PER_BUS);
    CHECK(dmaUse().claimed == before.claimed - DMA_CHANNELS_PER_BUS);
    CHECK(sim::pioProgramWordsUsed(pio0) == wordsBefore); // the programs of bus 0 stay
    CHECK(decodeTx(LINES[0].txPin).empty());
    CHECK_FALSE(sim::pinLevel(LINES[0].txPin)); // TX LOW: no pulse on the line
    CHECK(sim::irqHandler(DMA_IRQ_0) != nullptr); // the RX interrupt of the other buses
    CHECK(irq_is_enabled(DMA_IRQ_0));

    const uint64_t startUs = sim::now() + REMOTE_START_DELAY_US;
    const std::vector<uint8_t> frame0 = remoteGroupWrite(0);
    remoteSend(startUs, frame0);
    for (size_t n = 1; n < EXTRA_LINES; ++n)
    {
        remoteSend(simLines[n], startUs, remoteGroupWrite(static_cast<uint8_t>(n + 1)));
    }
    sim::advance(FRAME_RUN_US);
    REQUIRE(bus->telegramReceived());
    checkAcknowledge(decodeTx(PIN_EIB_TX), startUs + (frame0.size() - 1) * RemoteCharUs);
    for (size_t n = 1; n < EXTRA_LINES; ++n)
    {
        CHECK(extraBuses[n]->telegramReceived());
    }
}

#if SBLIB_BUS_COUNT > 2
TEST_CASE("several buses: the end of the last bus in a PIO block removes its programs there", "[rp2350][bus][extra]")
{
    startBuses();
    timerLineC.end();
    CHECK(claimedStateMachines(pio1) == 0);
    CHECK(sim::pioProgramWordsUsed(pio1) == 0);
    timerLineB.end();
    CHECK(sim::irqHandler(DMA_IRQ_0) != nullptr); // bus 0 needs it
}
#endif

TEST_CASE("several buses: the RX interrupt of all buses ends with the last bus, bus 0 may end first",
          "[rp2350][bus][extra]")
{
    startBuses();
    timer16_1.end();
    CHECK(sim::irqHandler(DMA_IRQ_0) != nullptr);
    CHECK(irq_is_enabled(DMA_IRQ_0));

    // Bus 1 in PIO0 still receives: the programs of the block and the shared interrupt stay
    remoteSend(simLines[0], sim::now() + REMOTE_START_DELAY_US, remoteGroupWrite(1));
    sim::advance(FRAME_RUN_US);
    CHECK(extraBuses[0]->telegramReceived());

    for (const LineHardware& line: LINES)
    {
        line.timer->end();
    }
    CHECK(sim::irqHandler(DMA_IRQ_0) == nullptr);
    CHECK_FALSE(irq_is_enabled(DMA_IRQ_0));
    CHECK(sim::pioProgramWordsUsed(pio0) == 0);
}

TEST_CASE("several buses: the pad of each RX pin inverts the input as its bus coupler needs, the TX pins keep theirs",
          "[rp2350][bus][extra][rx_inverted]")
{
    // RP2350 datasheet, GPIO0_CTRL.INOVER (9.11.1): the bus of a line with an inverting coupler inverts its RX input
    startBuses();
    const uint32_t rxPins[] = {PIN_EIB_RX, LINES[0].rxPin, LINES[EXTRA_LINES - 1].rxPin};
    for (const uint32_t rxPin: rxPins)
    {
        INFO("RX pin GPIO" << digitalPinToGpio(rxPin));
        CHECK(sim::pinConfig(digitalPinToGpio(rxPin)).inputInverted == RX_INVERTED);
        CHECK(gpio_get(digitalPinToGpio(rxPin))); // idle: HIGH after the pad, as with the LPC11xx
    }
    const uint32_t txPins[] = {PIN_EIB_TX, LINES[0].txPin, LINES[EXTRA_LINES - 1].txPin};
    for (const uint32_t txPin: txPins)
    {
        INFO("TX pin GPIO" << digitalPinToGpio(txPin));
        CHECK_FALSE(sim::pinConfig(digitalPinToGpio(txPin)).inputInverted);
    }
}
