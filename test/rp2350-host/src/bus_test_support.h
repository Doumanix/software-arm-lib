/*
 *  bus_test_support.h - Helpers of the KNX bus host tests (test_bus*.cpp): bus start on the
 *                       simulated line, decoding of the TX pin, sending of other devices.
 *                       Implemented in bus_test_support.cpp.
 *
 *  The other device on the bus is the Peer model. It watches our TX pin (sim::onPinChange), decodes
 *  our frames and acknowledges them (ACK, NACK, BUSY or nothing), can start its own frame together
 *  with ours (collision), and can send a series of telegrams like a download with repetitions when
 *  our acknowledge is missing. All its actions are hardware events of the simulation, so it keeps
 *  working while the code under test busy waits (Bus::pause()).
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_TEST_RP2350_BUS_TEST_SUPPORT_H_
#define SBLIB_TEST_RP2350_BUS_TEST_SUPPORT_H_

#include <sblib/eib/bus.h>
#include <sblib/eib/bcu_const.h>
#include <sblib/eib/bus_const.h>
#include <sblib/io_pin_names.h>

#include "pico_sim.h"
#include "test_bus.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bustest
{

    // KNX 03_02_02 1.2.2.7, Figure 20, page 16: bit time 1/9600 s (104.2 us, the library sends on whole us), pulse
    // duration 34 to 36 us, typically 35 us
    constexpr uint32_t BitTime = 104;
    constexpr uint32_t PulseTime = 35;
    constexpr uint32_t CharBits = 13;       // start, 8 data, parity, stop, 2 pause
    constexpr uint16_t OwnAddress = 0x1165; // 1.1.101
    constexpr uint16_t GroupAddress = 100;  // 0/0/100

    // Start bit to start bit of our characters: KNX 03_02_02 2.3.1, Figure 39 (tcp) allows 13 bit times - 2 us to
    // 13 bit times + 5 us (1352.2 to 1359.2 us). The library sends on its raster of BIT_TIME = 104 us: 10 bit times
    // up to the stop bit and 313 us (3 bit times of 1/9600 s, rounded) to the next start bit, always 1353 us.
    constexpr uint32_t CharTimeUs = 10 * BitTime + 313;
    // End of the stop bit to the start bit of the acknowledge: Figure 39 (tas), page 34: 15 bit times (1562.5 us),
    // at least 15 bit times - 5 us, at most 15 bit times + 20 us
    constexpr uint32_t AckDelayUs = 1563;
    // End of the stop bit of our frame to the start bit of its repetition without acknowledge: KNX 03_02_02 2.4.2
    // p. 40, "after an acknowledgement time-out of 15 bit times + 30 us" (A.7 p. 47) "repeat after 50 bit times",
    // so at least 65 bit times + 30 us (6800.8 us), in whole us rounded up
    constexpr int64_t NoAckRepeatGapUs = (65 * 1000000 + 30 * 9600 + 9599) / 9600;

    // n bit times of 1/9600 s (KNX 03_02_02 1.2.2.8, Figure 22) in us, rounded to the nearest us
    constexpr int64_t bitTimesUs(const int64_t n)
    {
        return (n * 1000000 + 4800) / 9600;
    }

    // At a captured start bit bus.cpp presets its timer with the time since the edge plus StartBitProcessingTime of
    // the platform (timer.h, RECV_WAIT_FOR_STARTBIT_OR_TELEND), the run time of its code between reading and setting
    // the timer. The simulation does not model the run time of the code, so from the start bit on the timer of the
    // library runs TimerLeadUs ahead of the bus (0 us with the value of the RP2350, which the simulation uses). The
    // cases for a limit of the library place their edges TimerLeadUs earlier and follow the constant. The cases for
    // what the specification requires on the bus (bit window of Figure 22, pause between characters of Figure 40,
    // repetition after 50 or 150 bit times) do not use TimerLeadUs: they fail if the timer leads the bus.
    constexpr int64_t TimerLeadUs = StartBitProcessingTime;

    class TestCallback : public CallbackBus
    {
    public:
        void finishedSendingTelegram(const bool successful) override
        {
            ++finished;
            lastSuccessful = successful;
        }
        [[nodiscard]] uint8_t getLayerStatus() const override
        {
            return layerStatus;
        }

        uint8_t layerStatus = BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
        int finished = 0;
        bool lastSuccessful = false;
    };

    // Knows GroupAddress. With a table (lengthByte is its first byte, as in BCU1/BCU2)
    // it knows it only from 2 entries on
    class TestAddrTables : public AddrTables
    {
    public:
        int indexOfAddr(const int addr) override
        {
            if (addr == GroupAddress && (!hasTable || lengthByte >= 2))
            {
                return 1;
            }
            return -1;
        }
        bool readAssocTable(uint32_t, uint8_t*, uint32_t) override { return false; }
        bool readAddrTable(const uint32_t offset, uint8_t* buffer, const uint32_t length) override
        {
            // the table holds only its length byte; the bus reads it at offset 0
            if (offset == 0)
            {
                ++lengthReads;
            }
            if (!hasTable || (offset + length > 1))
            {
                return false;
            }
            if (length == 1)
            {
                buffer[0] = lengthByte;
            }
            return true;
        }

        bool hasTable = false;
        uint8_t lengthByte = 0;
        int lengthReads = 0; //!< reads at offset 0, the length of the table
    };

    extern TestAddrTables addrTables;
    extern TestCallback callback;
    extern std::unique_ptr<TestBus> bus;

    // A decoded character sent by us (from the TX pin)
    struct SentChar
    {
        uint64_t startUs; // start of the start bit pulse
        uint8_t value;
        bool parityOk;
        int maxBitOffsetUs; // largest deviation of a pulse from the 104 us raster
        std::vector<uint32_t> widths;
    };

    struct Pulse
    {
        uint64_t startUs;
        uint32_t widthUs;
    };

    std::vector<Pulse> txPulses();
    // The pulses on the TX pin gpio of a bus (a further bus of a device with several buses)
    std::vector<Pulse> txPulses(uint gpio);
    // Decode characters from TX pulses (a pulse within +-20 us of the bit raster is a 0 bit)
    std::vector<SentChar> decodePulses(const std::vector<Pulse>& pulses);
    // Decode the characters on the TX pin
    std::vector<SentChar> decodeTx();
    // Decode the characters on the TX pin gpio of a bus
    std::vector<SentChar> decodeTx(uint gpio);
    // Another device sends the bytes, first start bit at startUs, 13 bit times per character
    void remoteSend(uint64_t startUs, const std::vector<uint8_t>& bytes);
    // The same on the line of the simulation (sim::connectLine(), line 0 is the one of startBus())
    void remoteSend(uint line, uint64_t startUs, const std::vector<uint8_t>& bytes);
    std::vector<uint8_t> withChecksum(std::vector<uint8_t> tel);
    // The bus couplers of the simulated device give RX inverted (PIN_EIB_RX_INVERTED of the board header, set by the
    // targets *_rx_inverted): startBus() and the tests of further lines invert the RX pins of their lines
    constexpr bool RX_INVERTED = PIN_EIB_RX_INVERTED != 0;
    // Fresh simulation, bus started and idle
    void startBus(uint32_t echoDelayUs = 2);
    // Duration of the timer interrupt handler of the bus before and after bus.cpp (busy wait), like
    // bus.cpp running from the flash with cache misses (up to about 40 us on the test board)
    extern uint32_t handlerBeforeUs;
    extern uint32_t handlerAfterUs;

    // A group telegram (0/0/100, GroupValueWrite 1) without checksum; sender is set by the bus
    std::vector<uint8_t> groupWrite();
    // Queue a telegram for sending, returns the expected bytes incl. sender and checksum
    std::vector<uint8_t> send(const std::vector<uint8_t>& tel);
    // Run until we sent at least count characters (or maxUs passed)
    std::vector<SentChar> runUntilSent(size_t count, uint64_t maxUs = 100000);
    uint64_t endOfStopBit(uint64_t charStartUs);
    void checkFrame(const std::vector<SentChar>& chars, size_t first, const std::vector<uint8_t>& expected);

    constexpr uint64_t RemoteCharUs = CharBits * BitTime; // 1352 us per character of a remote sender
    constexpr uint64_t StopEndUs = 11 * BitTime;          // start bit to end of stop bit
    constexpr uint64_t FrameGapUs = CharTimeUs + 120;     // no TX pulse for this long: our frame has ended
    constexpr int64_t AckSlotToleranceUs = 150;           // our acknowledge must start within AckDelayUs +- this
    // The acknowledge follows the received edges: this close to AckDelayUs, as checkReceived() of
    // test_bus_receive.cpp. A line read without the inversion of its bus coupler moves every edge by a pulse
    // (PulseTime).
    constexpr int64_t ACK_EDGE_TOLERANCE_US = 5;
    /**
     * The only character sent is ACK, AckDelayUs (+- ACK_EDGE_TOLERANCE_US) after the end of the stop bit of the last
     * character of the received frame, which started at @p lastCharUs
     */
    void checkAcknowledgeOnTime(const std::vector<SentChar>& chars, uint64_t lastCharUs);
    // Octets of a standard frame to an individual address, KNX 03_02_02 2.2.2 to 2.2.4: control field, source address,
    // destination address, length octet, TPCI octet
    constexpr size_t CONTROL_OCTET = 0;
    constexpr size_t SOURCE_HIGH_OCTET = 1;
    constexpr size_t SOURCE_LOW_OCTET = 2;
    constexpr size_t DESTINATION_HIGH_OCTET = 3;
    constexpr size_t DESTINATION_LOW_OCTET = 4;
    constexpr size_t TPCI_OCTET = 6;
    constexpr uint8_t CONTROL_STANDARD_LOW = 0xBC;         // standard frame, low priority, no repetition

    // Spans of simulated time that the tests run (a standard frame takes about 11 ms on the bus, 42 + 50 bit times
    // after begin() the bus is idle)
    constexpr uint64_t REMOTE_START_DELAY_US = 1000;       // a remote frame starts this long after "now"
    constexpr uint64_t LATE_ACK_US = 300;                  // a little later: the repetition is not started yet
    constexpr uint64_t ACK_MARGIN_US = 500;                // margin after the start of an acknowledge
    constexpr uint64_t FRAME_START_MARGIN_US = 2000;       // the frame of the bus has started after this
    constexpr uint64_t IN_FRAME_US = 3000;                 // inside the first frame the bus sends
    constexpr uint64_t FIRST_FRAME_DONE_US = 15000;        // the first frame is out, nothing has ended
    constexpr uint64_t ACK_WINDOW_DONE_US = 16000;         // the acknowledge window after the first frame is over
    constexpr uint64_t BUS_IDLE_US = 20000;                // begin(): INIT and the wait until IDLE
    constexpr uint64_t CHANGE_SETTLE_US = 30000;           // after a change of the bus: the frames before are over
    constexpr uint64_t AFTER_FRAME_MARGIN_US = 20000;      // margin for the answer after the last frame of a series
    constexpr uint64_t FIRST_REPETITIONS_US = 50000;       // the first repetitions of a frame without acknowledge
    constexpr uint64_t FRAME_AND_ACK_DONE_US = 100000;     // a frame, its acknowledge and the wait after it
    constexpr uint64_t EXTENDED_FRAME_DONE_US = 200000;    // an extended frame, its acknowledge and the wait after it
    constexpr uint64_t REPETITIONS_REST_US = 300000;       // the repetitions after the first frame are over
    constexpr uint64_t REPETITIONS_DONE_US = 400000;       // a frame without acknowledge and its 3 repetitions
    constexpr uint64_t COLLISIONS_DONE_US = 600000;        // frames that collide, repetitions and the wait after them
    constexpr uint64_t BUSY_REPETITIONS_DONE_US = 2000000; // BUSY answers up to the end of the repetitions

    // Offset in us of bit k (0 start bit, 1..8 data bits, 9 parity bit) of remote character n
    using BitOffset = std::function<int(size_t n, uint32_t k)>;
    extern const BitOffset noOffset;
    // BitOffset result: do not send this 0 bit (the test sends its own pulses instead)
    constexpr int OmitBit = -100000;

    uint64_t endOfStop(uint64_t charStartUs);
    // Positions (0 start bit .. 9 parity bit) of the 0 bits of a character
    std::vector<uint32_t> zeroBits(uint8_t value);
    // Another device sends the bytes with shifted bit edges; character n nominally at startUs + n * 1352 us
    void remoteSendTimed(uint64_t startUs, const std::vector<uint8_t>& bytes, const BitOffset& offset,
                         uint32_t pulseUs = PulseTime);
    std::string hex(const std::vector<uint8_t>& bytes);
    // The frame with the repeat flag cleared (repeated frame) and the checksum corrected
    std::vector<uint8_t> repeated(std::vector<uint8_t> frame);
    // Telegrams of another device (1.1.2), with checksum
    std::vector<uint8_t> remoteGroupWrite(uint8_t value = 0);
    std::vector<uint8_t> remoteConnect(uint8_t control = 0xB0);

    // One of our frames as seen on the TX pin
    struct TxFrame
    {
        std::vector<SentChar> chars;
        bool collided = false;    // overlaps a frame of the peer: we lost the arbitration or both sent
        bool acknowledge = false; // one character in the acknowledge slot after a frame of the peer

        [[nodiscard]] uint64_t startUs() const { return chars.front().startUs; }
        [[nodiscard]] uint64_t endOfStopUs() const { return endOfStop(chars.back().startUs); }
        [[nodiscard]] bool isAcknowledge() const { return acknowledge; }
        [[nodiscard]] std::vector<uint8_t> bytes() const
        {
            std::vector<uint8_t> b;
            for (const auto& c: chars)
            {
                b.push_back(c.value);
            }
            return b;
        }
    };

    enum class Reply : int
    {
        Ack = SB_BUS_ACK,
        Nack = SB_BUS_NACK,
        Busy = SB_BUS_BUSY,
        NackBusy = SB_BUS_NACK_BUSY,
        None = -1,
    };

    // Model of another bus device, see the file comment
    class Peer
    {
    public:
        struct Frame
        {
            uint64_t startUs;
            std::vector<uint8_t> bytes;

            [[nodiscard]] uint64_t endOfStopUs() const
            {
                return endOfStop(startUs + (bytes.size() - 1) * RemoteCharUs);
            }
        };

        // Acknowledges of our data frames in order, afterwards always `otherwise`
        std::vector<Reply> replies;
        Reply otherwise = Reply::Ack;
        // Start these frames together with our next data frames (offset after our start bit)
        std::vector<std::vector<uint8_t>> collideWith;
        uint32_t collideOffsetUs = 0;
        // Called at the first pulse of each of our frames that is no acknowledge
        std::function<void(uint64_t startUs)> onFrameStart;

        std::vector<TxFrame> ours; // our complete frames: data frames and acknowledges
        std::vector<Frame> sent;   // frames of the peer

        // Download: telegrams sent one after the other, each repeated up to 3 times without our ACK
        struct Download
        {
            std::vector<std::vector<uint8_t>> telegrams; // with checksum, repeat flag set
            std::vector<size_t> missFirstAck;            // indices: the peer does not hear our first ACK
            size_t current = 0;
            uint32_t attempt = 0;
            std::vector<uint32_t> attempts; // transmissions per telegram
            std::vector<bool> acknowledged;
            bool done = false;
            uint64_t doneUs = 0;
        } download;

        void attach()
        {
            sim::onPinChange(PIN_EIB_TX, [this](const bool level) { txChanged(level); });
        }

        void send(const uint64_t startUs, const std::vector<uint8_t>& bytes, const BitOffset& offset = noOffset)
        {
            remoteSendTimed(startUs, bytes, offset);
            sent.push_back({startUs, bytes});
        }

        void startDownload(const uint64_t startUs)
        {
            download.attempts.assign(download.telegrams.size(), 0);
            download.acknowledged.assign(download.telegrams.size(), false);
            transmit(startUs);
        }

        [[nodiscard]] std::vector<TxFrame> dataFrames() const
        {
            std::vector<TxFrame> result;
            for (const auto& f: ours)
            {
                if (!f.isAcknowledge())
                {
                    result.push_back(f);
                }
            }
            return result;
        }

        // Our acknowledge in the acknowledge slot after frame f of the peer, or nullptr
        [[nodiscard]] const TxFrame* acknowledgeOf(const Frame& f) const
        {
            for (const auto& o: ours)
            {
                const int64_t d = static_cast<int64_t>(o.startUs()) - static_cast<int64_t>(f.endOfStopUs());
                if (o.isAcknowledge() && d >= static_cast<int64_t>(AckDelayUs) - AckSlotToleranceUs &&
                    d <= static_cast<int64_t>(AckDelayUs) + AckSlotToleranceUs)
                {
                    return &o;
                }
            }
            return nullptr;
        }

    private:
        bool pulseOpen = false;
        uint64_t pulseStartUs = 0;
        std::vector<Pulse> pending; // pulses of our current frame
        size_t replyIndex = 0;

        [[nodiscard]] bool inAckSlot(const uint64_t t) const
        {
            for (const auto& f: sent)
            {
                const uint64_t slot = f.endOfStopUs() + AckDelayUs;
                if (t + 300 >= slot && t <= slot + 300)
                {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] bool overlapsPeer(const uint64_t from, const uint64_t to) const
        {
            for (const auto& f: sent)
            {
                if (from <= f.endOfStopUs() && f.startUs <= to)
                {
                    return true;
                }
            }
            return false;
        }

        void txChanged(const bool level)
        {
            const uint64_t now = sim::now();
            if (level)
            {
                if (pending.empty() && onFrameStart && !inAckSlot(now))
                {
                    onFrameStart(now);
                }
                if (pending.empty() && !collideWith.empty() && !inAckSlot(now))
                {
                    send(now + collideOffsetUs, collideWith.front());
                    collideWith.erase(collideWith.begin());
                }
                pulseOpen = true;
                pulseStartUs = now;
                return;
            }
            if (!pulseOpen)
            {
                return;
            }
            pulseOpen = false;
            pending.push_back({pulseStartUs, static_cast<uint32_t>(now - pulseStartUs)});
            const size_t count = pending.size();
            sim::atHardware(std::max(pulseStartUs + FrameGapUs, now),
                            [this, count]()
                            {
                                if (pending.size() == count)
                                {
                                    frameEnded();
                                }
                            });
        }

        void frameEnded()
        {
            TxFrame f{decodePulses(pending)};
            pending.clear();
            f.collided = overlapsPeer(f.startUs(), f.endOfStopUs());
            f.acknowledge = f.chars.size() == 1 && inAckSlot(f.startUs());
            ours.push_back(f);
            if (f.collided || f.isAcknowledge())
            {
                return;
            }

            Reply r = otherwise;
            if (replyIndex < replies.size())
            {
                r = replies[replyIndex];
            }
            ++replyIndex;
            if (r != Reply::None)
            {
                send(f.endOfStopUs() + AckDelayUs, {static_cast<uint8_t>(r)});
            }
        }

        void transmit(const uint64_t startUs)
        {
            auto bytes = download.telegrams[download.current];
            if (download.attempt > 0)
            {
                bytes = repeated(bytes);
            }
            ++download.attempts[download.current];
            send(startUs, bytes);
            const size_t index = sent.size() - 1;
            sim::atHardware(sent.back().endOfStopUs() + AckDelayUs + 3000, [this, index]() { checkAck(index); });
        }

        void checkAck(const size_t index)
        {
            const Frame f = sent[index];
            const TxFrame* ack = acknowledgeOf(f);
            bool heard = ack != nullptr && ack->chars[0].value == SB_BUS_ACK;
            const auto& miss = download.missFirstAck;
            if (heard && download.attempt == 0 && std::find(miss.begin(), miss.end(), download.current) != miss.end())
            {
                heard = false;
            }

            // KNX 03_02_02 2.4.2 p. 40: next frame or repetition after 50 bit times line idle after the acknowledge
            // (slot), up to 3 repetitions (default of nak_retry, KNX 03_05_01 4.3.3 PID_MAX_RETRY_COUNT)
            constexpr int64_t IdleUs = bitTimesUs(50);
            constexpr uint32_t Repetitions = 3;
            if (heard)
            {
                download.acknowledged[download.current] = true;
                next(ack->startUs() + StopEndUs + IdleUs);
            }
            else if (download.attempt < Repetitions)
            {
                ++download.attempt;
                transmit(f.endOfStopUs() + AckDelayUs + StopEndUs + IdleUs);
            }
            else
            {
                next(f.endOfStopUs() + AckDelayUs + StopEndUs + IdleUs);
            }
        }

        void next(const uint64_t startUs)
        {
            download.attempt = 0;
            if (++download.current < download.telegrams.size())
            {
                transmit(startUs);
            }
            else
            {
                download.done = true;
                download.doneUs = startUs;
            }
        }
    };

    // The application: takes received telegrams in its main loop, needs processUs per telegram
    struct Consumer
    {
        uint32_t processUs = 0;
        std::function<void()> onTelegram; // e.g. a flash write with bus pause, runs in the main loop
        std::vector<std::vector<uint8_t>> received;
        std::vector<uint64_t> receivedUs;
        bool holding = false;
        uint64_t busyUntilUs = 0;

        void poll()
        {
            if (holding && sim::now() >= busyUntilUs)
            {
                bus->discardReceivedTelegram();
                holding = false;
            }
            if (!holding && bus->telegramReceived())
            {
                received.emplace_back(bus->telegram, bus->telegram + bus->telegramLen);
                receivedUs.push_back(sim::now());
                if (onTelegram)
                {
                    onTelegram();
                }
                holding = true;
                busyUntilUs = sim::now() + processUs;
            }
        }
    };

    // Main loop: run the simulation for us microseconds, the consumer polls every stepUs
    void runMain(Consumer& consumer, uint64_t us, uint32_t stepUs = 50);

} // namespace bustest

#endif /* SBLIB_TEST_RP2350_BUS_TEST_SUPPORT_H_ */
