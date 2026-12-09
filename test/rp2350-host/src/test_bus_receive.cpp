/*
 *  test_bus_receive.cpp - Host tests of the KNX TP1 bus (sblib src/eib/bus.cpp) on the simulated bus line:
 *                         reception with shifted bit edges, longer pauses between characters and spikes (KNX
 *                         03_02_02 1.2.2.8, Figure 22; 2.3.1, Figure 40) and the acknowledge depending on the
 *                         addressing (2.4.2; KNX 03_05_01 4.16.3.3).
 *
 *  Where the library sets a value of its own, the case says so. The code is named by function, state and
 *  constant of sblib/src/eib/bus.cpp and sblib/inc/sblib/eib/bus_const.h; the other device is the model Peer
 *  of bus_test_support.h.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "bus_test_support.h"

#include "sblib/eib/bus.h"
#include "sblib/eib/bus_const.h"
#include "sblib/io_pin_names.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <hardware/gpio.h> // simulation: sim::
#include <hardware/irq.h>
#include <hardware/timer.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace bustest;

// ------------------------------------------------------------------ jitter and spikes

namespace
{

    struct RxResult
    {
        bool received = false;
        std::vector<uint8_t> bytes;
        bool acknowledged = false;
        int64_t ackDelayUs = 0; // after the end of the stop bit of the last character as sent
        bool recovered = false; // a clean telegram afterwards is received and acknowledged
    };

    /**
     * The peer sends tel to us with shifted bit edges; extra() adds disturbances (spikes) relative to the
     * start t0. Afterwards a clean telegram checks that the bus is not stuck.
     */
    RxResult receiveWith(const std::vector<uint8_t>& tel, const BitOffset& offset,
                         const std::function<void(uint64_t t0)>& extra = {}, const uint32_t pulseUs = PulseTime)
    {
        startBus();
        Peer peer;
        peer.attach();
        const uint64_t t0 = sim::now() + 1000;
        remoteSendTimed(t0, tel, offset, pulseUs);
        peer.sent.push_back({t0, tel});
        if (extra)
        {
            extra(t0);
        }
        sim::advance(40000);

        RxResult r;
        r.received = bus->telegramReceived();
        if (r.received)
        {
            r.bytes.assign(bus->telegram, bus->telegram + bus->telegramLen);
        }
        const uint64_t lastChar = t0 + (tel.size() - 1) * RemoteCharUs + offset(tel.size() - 1, 0);
        for (const auto& f: peer.ours)
        {
            if (f.isAcknowledge() && f.chars[0].value == SB_BUS_ACK)
            {
                r.acknowledged = true;
                r.ackDelayUs = static_cast<int64_t>(f.startUs()) - static_cast<int64_t>(endOfStop(lastChar));
            }
        }

        bus->discardReceivedTelegram();
        const auto clean = remoteGroupWrite(1);
        const uint64_t t1 = sim::now() + 1000;
        peer.send(t1, clean);
        sim::advance(40000);
        r.recovered = bus->telegramReceived() &&
                      std::vector<uint8_t>(bus->telegram, bus->telegram + bus->telegramLen) == clean &&
                      peer.acknowledgeOf({t1, clean}) != nullptr;
        return r;
    }

    const auto toUs = withChecksum({0xB0, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60, 0x80});

    // All data and parity bits (not the start bits) shifted by d us
    BitOffset dataBits(const int d)
    {
        return [d](size_t, const uint32_t k)
        {
            if (k == 0)
            {
                return 0;
            }
            return d;
        };
    }

    // Data and parity bits alternately early by e and late by l
    BitOffset alternating(const int e, const int l)
    {
        return [e, l](const size_t n, const uint32_t k)
        {
            if (k == 0)
            {
                return 0;
            }
            if ((n + k) % 2)
            {
                return l;
            }
            return -e;
        };
    }

    // Only the 0 bits that follow a 0 bit (the start bit or a data bit) shifted by d us, the others on time
    BitOffset afterZeroBit(const std::vector<uint8_t>& tel, const int d)
    {
        return [tel, d](const size_t n, const uint32_t k)
        {
            const auto zeros = zeroBits(tel[n]);
            if (k == 0 || std::find(zeros.begin(), zeros.end(), k - 1) == zeros.end())
            {
                return 0;
            }
            return d;
        };
    }

    // Character 1 (start bit and all bits) shifted by d: the pause after character 0 is longer by d
    BitOffset secondCharacter(const int d)
    {
        return [d](const size_t n, uint32_t)
        {
            if (n == 1)
            {
                return d;
            }
            return 0;
        };
    }

    void checkReceived(const RxResult& r)
    {
        CHECK(r.received);
        CHECK(r.bytes == toUs);
        CHECK(r.acknowledged);
        CHECK(std::llabs(r.ackDelayUs - static_cast<int64_t>(AckDelayUs)) <= 5);
        CHECK(r.recovered);
    }

    void checkRejected(const RxResult& r)
    {
        CHECK_FALSE(r.received);
        CHECK_FALSE(r.acknowledged);
        CHECK(r.recovered);
    }

    // All data and parity bits d us late: received and acknowledged; returns whether RX_TIMING_ERROR_SPIKE was set
    bool receivedWithTimingError(const int d)
    {
        uint16_t rxError = RX_OK;
        const auto sample = [&rxError](const uint64_t t0)
        {
            // Bus::handleTelegram() clears rx_error when it takes the telegram: read it after the stop bit of the
            // last character, before the end of the telegram (2 bit times + 30 us)
            const uint64_t lastChar = t0 + (toUs.size() - 1) * RemoteCharUs;
            sim::atHardware(endOfStop(lastChar) + 50, [&rxError]() { rxError = bus->rx_error; });
        };
        checkReceived(receiveWith(toUs, dataBits(d), sample));
        return (rxError & RX_TIMING_ERROR_SPIKE) != 0;
    }

} // namespace

TEST_CASE("bus jitter: bit edges within the KNX window -7..+33 us are received and acknowledged",
          "[rp2350][bus][jitter]")
{
    // Window n bit times -7/+33 us (KNX 03_02_02 1.2.2.8, Figure 22, page 18): BIT_OFFSET_MIN, BIT_OFFSET_MAX,
    // RECV_BITS_OF_BYTE
    SECTION("all bits 33 us late")
    {
        checkReceived(receiveWith(toUs, dataBits(33)));
    }
    SECTION("all bits 7 us early")
    {
        checkReceived(receiveWith(toUs, dataBits(-7)));
    }
    SECTION("alternating 7 us early and 33 us late")
    {
        checkReceived(receiveWith(toUs, alternating(7, 33)));
    }
    SECTION("pulses 25 and 70 us wide") // Figure 22: pulse duration 25 to 70 us; bus.cpp only uses falling edges
    {
        checkReceived(receiveWith(toUs, noOffset, {}, 25));
        checkReceived(receiveWith(toUs, noOffset, {}, 70));
    }
}

TEST_CASE("bus jitter: bit edges up to 35 us early are still accepted (bus.cpp tolerance)", "[rp2350][bus][jitter]")
{
    // RECV_BITS_OF_BYTE: "check window should be at least n*104-7us *** we use -35us to be more tolerant". The timer
    // of the library runs TimerLeadUs ahead (bus_test_support.h): 35 us early on its timer is the last edge inside
    // the tolerance.
    checkReceived(receiveWith(toUs, dataBits(-20)));
    DYNAMIC_SECTION("35 us early on the timer of the library (" << 35 + TimerLeadUs << " us on the bus)")
    {
        checkReceived(receiveWith(toUs, dataBits(static_cast<int>(-35 - TimerLeadUs))));
    }
}

TEST_CASE("bus jitter: bit edges outside the window are rejected, the bus recovers", "[rp2350][bus][jitter]")
{
    // >= 69 us late: the edge belongs to the next bit (BIT_WAIT_TIME). More than 35 us early on the timer of the
    // library (see "up to 35 us early") there are two limits: after a 0 bit RECV_BITS_OF_BYTE ignores the edge
    // (BIT_TIME - 35, section "only after 0 bits"), after 1 bits it lies before BIT_WAIT_TIME of the bit before and
    // belongs to that one (also in "all bits"). Each gives a wrong character, parity or checksum fails.
    constexpr auto TooEarlyUs = static_cast<int>(-36 - TimerLeadUs);
    SECTION("all bits 70 us late")
    {
        checkRejected(receiveWith(toUs, dataBits(70)));
    }
    DYNAMIC_SECTION("all bits 36 us early on the timer of the library (" << -TooEarlyUs << " us on the bus)")
    {
        checkRejected(receiveWith(toUs, dataBits(TooEarlyUs)));
    }
    DYNAMIC_SECTION("36 us early on the timer of the library (" << -TooEarlyUs
                    << " us on the bus) only after 0 bits, the edges after 1 bits on time")
    {
        checkRejected(receiveWith(toUs, afterZeroBit(toUs, TooEarlyUs)));
    }
}

TEST_CASE("bus jitter: a bit edge later than the KNX window is accepted and marked as a timing error",
          "[rp2350][bus][jitter]")
{
    // KNX 03_02_02 1.2.2.8, Figure 22 p. 18: the edge of bit n is accepted from n bit times - 7 us to n bit times
    // + 33 us. RECV_BITS_OF_BYTE marks a later edge with RX_TIMING_ERROR_SPIKE (BIT_OFFSET_MAX); rx_error is not part
    // of `valid` (Bus::handleTelegram()), so the telegram is still taken and acknowledged, edges up to 66 us late
    // belong to their bit. Figure 22 requires the window on the bus, so the last edge inside is placed on the bus. The
    // mark is a limit of the library, checked on its timer, which runs TimerLeadUs ahead (bus_test_support.h): the
    // first edge outside comes TimerLeadUs earlier on the bus. Early edges are taken down to 35 us early without a
    // mark (see "up to 35 us early"): the lower limit of the window (-7 us) shows no behaviour.
    constexpr int64_t LastInsideUs = 33; // Figure 22
    constexpr int64_t FirstOutsideUs = LastInsideUs + 1;
    DYNAMIC_SECTION("all bits " << LastInsideUs << " us late on the bus: inside the window, not marked")
    {
        CHECK_FALSE(receivedWithTimingError(static_cast<int>(LastInsideUs)));
    }
    DYNAMIC_SECTION("all bits " << FirstOutsideUs << " us late on the timer of the library ("
                    << FirstOutsideUs - TimerLeadUs << " us on the bus): outside the window, marked")
    {
        CHECK(receivedWithTimingError(static_cast<int>(FirstOutsideUs - TimerLeadUs)));
    }
    SECTION("all bits 40 us late")
    {
        CHECK(receivedWithTimingError(40));
    }
    SECTION("all bits 60 us late")
    {
        CHECK(receivedWithTimingError(60));
    }
}

TEST_CASE("bus jitter: a longer pause between characters ends the telegram after 13 bit times + 30 us",
          "[rp2350][bus][jitter]")
{
    // KNX 03_02_02 2.3.1, Figure 40 p. 35 (inner_frame_char): from start bit to start bit of two characters of a
    // frame at most 13 bit times + 30 us = 13 / 9600 s + 30 us = 1354.2 + 30 = 1384.2 us. In whole us the last
    // start bit inside is 1384 us after the previous one. The specification only requires to accept it; that the
    // next us ends the frame (MAX_CHAR_START_TO_START_TIME) is the limit of the library.
    constexpr int64_t LastInsideUs = 13 * 1000000 / 9600 + 30; // 1384 us
    constexpr int64_t FirstOutsideUs = LastInsideUs + 1;      // 1385 us, limit of the library
    // Figure 40 requires the acceptance on the bus, so the last start bit inside is placed on the bus. The end of the
    // frame is checked on the timer of the library, which runs TimerLeadUs ahead (bus_test_support.h): on the bus the
    // first start bit outside comes TimerLeadUs earlier. The remote sender places its characters RemoteCharUs apart.
    constexpr auto Base = static_cast<int64_t>(RemoteCharUs);
    DYNAMIC_SECTION(LastInsideUs << " us start bit to start bit on the bus: one telegram")
    {
        checkReceived(receiveWith(toUs, secondCharacter(static_cast<int>(LastInsideUs - Base))));
    }
    DYNAMIC_SECTION(FirstOutsideUs << " us start bit to start bit on the timer of the library ("
                    << FirstOutsideUs - TimerLeadUs
                    << " us on the bus): limit of the library, the telegram is split and rejected")
    {
        checkRejected(receiveWith(toUs, secondCharacter(static_cast<int>(FirstOutsideUs - TimerLeadUs - Base))));
    }
}

namespace
{

    // Short low pulses on the bus at t0 + atUs
    std::function<void(uint64_t)> spikes(const std::vector<std::pair<int64_t, uint32_t>>& atAndWidth)
    {
        return [atAndWidth](const uint64_t t0)
        {
            for (const auto& s: atAndWidth)
            {
                sim::remoteLow(static_cast<uint64_t>(static_cast<int64_t>(t0) + s.first), s.second);
            }
        };
    }

    // A 0 bit of toUs in character 1: data bit 2 of 0x11 is 0 (position 3)
    constexpr int64_t ZeroBitUs = static_cast<int64_t>(RemoteCharUs) + 3 * BitTime;
    // A 1 bit of toUs in character 1: data bit 0 of 0x11 is 1 (position 1)
    constexpr int64_t OneBitUs = static_cast<int64_t>(RemoteCharUs) + 1 * BitTime;

} // namespace

TEST_CASE("bus spikes: short pulses on the idle bus do not disturb the next telegram", "[rp2350][bus][spike]")
{
    // Bus::timerInterruptHandler() ignores a falling edge if the bus is high again within ZERO_BIT_MIN_TIME
    // (3 us); a longer pulse starts the reception of a (wrong) character
    for (const uint32_t width: {1u, 2u, 3u, 4u, 6u, 10u})
    {
        DYNAMIC_SECTION("spike " << width << " us, 3 ms before the telegram")
        {
            checkReceived(receiveWith(toUs, noOffset, spikes({{-3000, width}})));
        }
    }
}

TEST_CASE("bus spikes: inside a telegram", "[rp2350][bus][spike]")
{
    // A falling edge counts only if the bus stays low for more than 3 us (ZERO_BIT_MIN_TIME,
    // Bus::timerInterruptHandler()). This is a limit of the library: KNX 03_02_02 Figure 22 gives a pulse duration
    // of at least 25 us for a 0 bit and no limit for a spike.
    SECTION("3 us in the middle of a 1 bit: ignored")
    {
        checkReceived(receiveWith(toUs, noOffset, spikes({{OneBitUs + 50, 3}})));
    }
    SECTION("4 us in the middle of a 1 bit: a 0 bit, parity error, rejected")
    {
        checkRejected(receiveWith(toUs, noOffset, spikes({{OneBitUs + 50, 4}})));
    }
    for (const int64_t at: {5, 10, 20})
    {
        DYNAMIC_SECTION("bus high for 1 us inside a 0 bit pulse at +" << at << " us: ignored")
        {
            // 2nd falling edge: captured, but too early for the next bit, RECV_BITS_OF_BYTE ignores it
            const BitOffset omit = [](const size_t n, const uint32_t k)
            {
                if (n == 1 && k == 3)
                {
                    return OmitBit;
                }
                return 0;
            };
            checkReceived(receiveWith(toUs, omit,
                                      [at](const uint64_t t0)
                                      {
                                          sim::remoteLow(static_cast<uint64_t>(static_cast<int64_t>(t0) + ZeroBitUs),
                                                         static_cast<uint32_t>(at));
                                          sim::remoteLow(
                                                  static_cast<uint64_t>(static_cast<int64_t>(t0) + ZeroBitUs + at + 1),
                                                  static_cast<uint32_t>(PulseTime - at - 1));
                                      }));
        }
    }
    SECTION("2 us spike ending 8 us before a 0 bit: both seen, the 0 bit is used")
    {
        checkReceived(receiveWith(toUs, noOffset, spikes({{ZeroBitUs - 10, 2}})));
    }
}

TEST_CASE("bus spikes: a spike shortly before a 0 bit must not hide the 0 bit", "[rp2350][bus][spike]")
{
    // bus.cpp rejects the spike (bus high again); the edge of the 0 bit 4 us after the end of the spike must still
    // be captured, as the capture of the LPC11xx captures every falling edge.
    checkReceived(receiveWith(toUs, noOffset, spikes({{ZeroBitUs - 6, 2}})));
}

TEST_CASE("bus acknowledge: with the transport layer off every frame is taken, only addressed ones are acknowledged",
          "[rp2350][bus][ack]")
{
    // KNX 03_02_02 2.4.2: acknowledge after addressing check; a frame to another individual address gets none.
    // The application (ft12, knx-if) still gets every frame when the TL is off (bus.cpp)
    constexpr uint16_t ForeignAddress = 0x1201;
    const auto toIndividual = [](const uint16_t address)
    {
        return withChecksum({0xB0, 0x11, 0x02, static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address & 0xff),
                             0x60, 0x80});
    };
    struct Case
    {
        const char* name;
        std::vector<uint8_t> frame;
        bool tlOff;
        bool taken;
        bool acknowledged;
    };
    const std::vector<Case> cases = {
            {"foreign individual address, TL off", toIndividual(ForeignAddress), true, true, false},
            {"own individual address, TL off", toIndividual(OwnAddress), true, true, true},
            {"known group address, TL off", remoteGroupWrite(1), true, true, true},
            {"foreign individual address, TL on", toIndividual(ForeignAddress), false, false, false},
    };
    for (const auto& c: cases)
    {
        DYNAMIC_SECTION(c.name)
        {
            startBus();
            if (c.tlOff)
            {
                callback.layerStatus = BCU_STATUS_LINK_LAYER;
            }
            Peer peer;
            peer.attach();
            Consumer consumer;
            peer.send(sim::now() + 1000, c.frame);
            runMain(consumer, 60000);
            CHECK(consumer.received.size() == static_cast<size_t>(c.taken));
            REQUIRE(peer.sent.size() == 1);
            CHECK((peer.acknowledgeOf(peer.sent[0]) != nullptr) == c.acknowledged);
        }
    }
}

TEST_CASE("bus acknowledge: an address table of length 0 accepts all group addresses, length 1 none",
          "[rp2350][bus][ack]")
{
    // KNX 03_05_01 4.16.3.3.1: length 0 accepts and acknowledges every group telegram (the upper layers find no
    // object), length 1 (only our individual address) none. The table of SYSTEM B counts only group addresses
    // (4.16.8.2.4), there length 1 is one group address, see test_bus_receive_systemb.cpp of the lib tests
    constexpr uint8_t UnknownGroupAddress = GroupAddress + 1;
    const auto unknownGroupWrite = withChecksum({0xBC, 0x11, 0x02, 0x00, UnknownGroupAddress, 0xE1, 0x00, 0x81});
    struct Case
    {
        uint8_t length;
        bool taken;
    };
    for (const auto& c: {Case{0, true}, Case{1, false}, Case{2, false}})
    {
        DYNAMIC_SECTION("table length " << static_cast<int>(c.length))
        {
            startBus();
            addrTables.hasTable = true;
            addrTables.lengthByte = c.length;
            Peer peer;
            peer.attach();
            Consumer consumer;
            peer.send(sim::now() + 1000, unknownGroupWrite);
            peer.send(sim::now() + 60000, remoteGroupWrite());
            runMain(consumer, 120000);
            addrTables = TestAddrTables{};
            REQUIRE(peer.sent.size() == 2);
            CHECK((peer.acknowledgeOf(peer.sent[0]) != nullptr) == c.taken);
            CHECK((peer.acknowledgeOf(peer.sent[1]) != nullptr) == (c.length != 1));
            CHECK(consumer.received.size() == static_cast<size_t>(c.taken) + static_cast<size_t>(c.length != 1));
        }
    }
}

TEST_CASE("bus acknowledge: the length of the address table is read only for an unknown group address",
          "[rp2350][bus][ack]")
{
    // Bus::handleTelegram(): a known group address needs no length, an unknown one reads it once (a table of length
    // 0 accepts it)
    constexpr uint8_t UnknownGroupAddress = GroupAddress + 1;
    const auto unknownGroupWrite = withChecksum({0xBC, 0x11, 0x02, 0x00, UnknownGroupAddress, 0xE1, 0x00, 0x81});
    struct Case
    {
        bool known;
        int lengthReads;
    };
    for (const auto& c: {Case{true, 0}, Case{false, 1}})
    {
        DYNAMIC_SECTION("known group address " << c.known)
        {
            startBus();
            addrTables.hasTable = true;
            addrTables.lengthByte = 2;
            Peer peer;
            peer.attach();
            Consumer consumer;
            if (c.known)
            {
                peer.send(sim::now() + 1000, remoteGroupWrite());
            }
            else
            {
                peer.send(sim::now() + 1000, unknownGroupWrite);
            }
            runMain(consumer, 60000);
            const int lengthReads = addrTables.lengthReads;
            addrTables = TestAddrTables{};
            REQUIRE(peer.sent.size() == 1);
            CHECK((peer.acknowledgeOf(peer.sent[0]) != nullptr) == c.known);
            CHECK(lengthReads == c.lengthReads);
        }
    }
}

// ------------------------------------------------------------------ acknowledge of faulty and foreign frames

namespace
{

    // Short acknowledge characters: KNX 03_02_02 2.2.7, Figure 37 p. 32
    constexpr uint8_t AckChar = 0xCC; // 1100 1100
    constexpr uint8_t NakChar = 0x0C; // 0000 1100

    // KNX 03_02_02 2.3.1, Figure 39 p. 34 (tas): end of the stop bit to the start bit of the acknowledge 15 bit times
    // (1562.5 us) - 5 us to + 20 us, in whole us outwards
    constexpr int64_t AckSlotMinUs = 1557;
    constexpr int64_t AckSlotMaxUs = 1583;

    constexpr uint16_t ForeignAddress = 0x1201; // 1.2.1
    constexpr uint8_t UnknownGroupAddress = GroupAddress + 1;

    // Frames of 1.1.2 (8 characters with the check octet): individual, group, broadcast
    std::vector<uint8_t> toIndividual(const uint16_t address)
    {
        return withChecksum({0xB0, 0x11, 0x02, static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address & 0xff),
                             0x60, 0x80});
    }

    std::vector<uint8_t> toGroup(const uint16_t address)
    {
        return withChecksum({0xBC, 0x11, 0x02, static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address & 0xff),
                             0xE1, 0x00, 0x81});
    }

    // L_Data_Extended frame (KNX 03_02_02 2.2.5, Figure 32) of 1.1.2 to our individual address, apduLength octets
    // after the TPCI octet
    std::vector<uint8_t> extendedToUs(const uint8_t apduLength)
    {
        std::vector<uint8_t> tel = {0x3C, 0x60, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, apduLength, 0x00};
        for (uint8_t i = 0; i < apduLength; ++i)
        {
            tel.push_back(static_cast<uint8_t>(0x80 + i));
        }
        return withChecksum(tel);
    }

    // L_Data_Extended frame of 8 characters to our individual address: header up to the length field and the check
    // octet, no TPCI. KNX 03_02_02 2.4.2 p. 38: an extended frame needs at least 9 characters.
    std::vector<uint8_t> extendedOf8Characters()
    {
        return withChecksum({0x3C, 0x60, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x00});
    }

    // Faults (KNX 03_02_02 2.5.3)
    std::vector<uint8_t> checksumError(std::vector<uint8_t> frame)
    {
        frame.back() ^= 0x01;
        return frame;
    }

    // Parity bit of character n inverted, the data bits as sent: a 0 parity bit is left out, a 1 parity bit
    // becomes a 0 bit (extra pulse)
    struct Fault
    {
        BitOffset offset = noOffset;
        std::function<void(uint64_t t0)> extra;
    };

    Fault parityError(const std::vector<uint8_t>& frame, const size_t n)
    {
        const auto zeros = zeroBits(frame[n]);
        if (std::find(zeros.begin(), zeros.end(), 9u) != zeros.end())
        {
            return {[n](const size_t c, const uint32_t k)
                    {
                        if (c == n && k == 9)
                        {
                            return OmitBit;
                        }
                        return 0;
                    },
                    {}};
        }
        return {noOffset, [n](const uint64_t t0) { sim::remoteLow(t0 + n * RemoteCharUs + 9 * BitTime, PulseTime); }};
    }

    // A 0 bit inside the stop bit of character n (framing error)
    Fault stopBitError(const size_t n)
    {
        return {noOffset,
                [n](const uint64_t t0) { sim::remoteLow(t0 + n * RemoteCharUs + 10 * BitTime + 20, PulseTime); }};
    }

    enum class Answer
    {
        None,
        Ack,
        Nak,
        Other,
    };

    const char* name(const Answer a)
    {
        switch (a)
        {
            case Answer::None:
                return "none";
            case Answer::Ack:
                return "ACK";
            case Answer::Nak:
                return "NAK";
            default:
                return "other";
        }
    }

    struct Reaction
    {
        Answer answer = Answer::None;
        int64_t delayUs = 0; // end of the stop bit of the frame to the start bit of our answer
        size_t taken = 0;    // frames passed to the layer above
    };

    // Our only transmission after the frame f of the peer
    Reaction reactionTo(const Peer& peer, const Peer::Frame& f, const Consumer& consumer)
    {
        Reaction r;
        r.taken = consumer.received.size();
        for (const auto& o: peer.ours)
        {
            if (o.startUs() < f.startUs)
            {
                continue;
            }
            if (r.answer != Answer::None || o.chars.size() != 1 || !o.chars[0].parityOk)
            {
                r.answer = Answer::Other;
                continue;
            }
            r.delayUs = static_cast<int64_t>(o.startUs()) - static_cast<int64_t>(f.endOfStopUs());
            if (o.chars[0].value == AckChar)
            {
                r.answer = Answer::Ack;
            }
            else if (o.chars[0].value == NakChar)
            {
                r.answer = Answer::Nak;
            }
            else
            {
                r.answer = Answer::Other;
            }
        }
        return r;
    }

    struct Setup
    {
        uint8_t layerStatus = BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
        bool tableLength0 = false; // address table of length 0: all group addresses
    };

    // The peer sends frame (with the fault) to a fresh bus, the application takes every frame at once
    Reaction answerTo(const std::vector<uint8_t>& frame, const Fault& fault = {}, const Setup& setup = {})
    {
        startBus();
        callback.layerStatus = setup.layerStatus;
        if (setup.tableLength0)
        {
            addrTables.hasTable = true;
            addrTables.lengthByte = 0;
        }
        Peer peer;
        peer.attach();
        Consumer consumer;
        const uint64_t t0 = sim::now() + 1000;
        peer.send(t0, frame, fault.offset);
        if (fault.extra)
        {
            fault.extra(t0);
        }
        runMain(consumer, 60000);
        addrTables = TestAddrTables{};
        return reactionTo(peer, peer.sent[0], consumer);
    }

    void check(const Reaction& r, const Answer answer, const size_t taken)
    {
        INFO("answer " << name(r.answer) << ", expected " << name(answer));
        CHECK(r.answer == answer);
        CHECK(r.taken == taken);
        if (answer != Answer::None)
        {
            CHECK(r.delayUs >= AckSlotMinUs);
            CHECK(r.delayUs <= AckSlotMaxUs);
        }
    }

} // namespace

TEST_CASE("bus acknowledge: a faulty frame addressed to us gets a NAK and is not taken", "[rp2350][bus][ack][nak]")
{
    // KNX 03_02_02 2.4.2 p. 39: "If the received Frame is not correct (...) then the remote Data Link Layer shall
    // send NAK-acknowledge", and it "shall not be passed to the Data Link Layer user". Not correct (2.5.3): parity,
    // start/stop bit (framing) or check octet wrong. Addressed by the received content (2.4.2 p. 38): own individual
    // address, group address of the table, broadcast, every group address with an address table of length 0
    // (KNX 03_05_01 4.16.3.3.1).
    const auto individual = toIndividual(OwnAddress);
    const auto group = toGroup(GroupAddress);
    SECTION("check octet, own individual address")
    {
        check(answerTo(checksumError(individual)), Answer::Nak, 0);
    }
    SECTION("check octet, group address of the table")
    {
        check(answerTo(checksumError(group)), Answer::Nak, 0);
    }
    SECTION("check octet, broadcast")
    {
        check(answerTo(checksumError(toGroup(0))), Answer::Nak, 0);
    }
    SECTION("check octet, unknown group address with an address table of length 0")
    {
        Setup setup;
        setup.tableLength0 = true;
        check(answerTo(checksumError(toGroup(UnknownGroupAddress)), {}, setup), Answer::Nak, 0);
    }
    SECTION("parity of character 1, own individual address")
    {
        check(answerTo(individual, parityError(individual, 1)), Answer::Nak, 0);
    }
    SECTION("parity of character 6, group address of the table")
    {
        check(answerTo(group, parityError(group, 6)), Answer::Nak, 0);
    }
    SECTION("parity of the check octet, own individual address")
    {
        check(answerTo(individual, parityError(individual, individual.size() - 1)), Answer::Nak, 0);
    }
    SECTION("stop bit of character 2, own individual address")
    {
        check(answerTo(individual, stopBitError(2)), Answer::Nak, 0);
    }
    SECTION("stop bit of character 7, group address of the table")
    {
        check(answerTo(group, stopBitError(7)), Answer::Nak, 0);
    }
}

TEST_CASE("bus acknowledge: the NAK comes at the time of the ACK", "[rp2350][bus][ack][nak]")
{
    // KNX 03_02_02 2.2.7 p. 32: every short acknowledge follows 15 bit times of idle time; Figure 39 p. 34 (tas)
    const auto frame = toIndividual(OwnAddress);
    const Reaction ack = answerTo(frame);
    const Reaction nak = answerTo(checksumError(frame));
    REQUIRE(ack.answer == Answer::Ack);
    REQUIRE(nak.answer == Answer::Nak);
    CHECK(nak.delayUs == ack.delayUs);
    CHECK(nak.delayUs >= AckSlotMinUs);
    CHECK(nak.delayUs <= AckSlotMaxUs);
}

TEST_CASE("bus acknowledge: faulty frames without NAK", "[rp2350][bus][ack][nak]")
{
    // KNX 03_02_02 2.4.2 p. 39: a frame that does not address us gets no acknowledge. 2.4.1 p. 37: an unknown frame
    // format gets none (recommended). 2.4.2 p. 38: a frame needs 8 to 23 characters (standard) or 9 to 263
    // (extended) to be correct; a frame outside these lengths is not correct and would get a NAK. The library
    // answers it with none, an own reading narrower than 2.4.2: below 8 characters (from 6 on the address field
    // would be complete), the extended frame of 8 characters and the standard frame above 23 characters: they do
    // not match the recognised frame format, and with APDU length 15 the long one is above the buffer and not
    // stored completely, so like a frame above the buffer size.
    SECTION("check octet, foreign individual address")
    {
        check(answerTo(checksumError(toIndividual(ForeignAddress))), Answer::None, 0);
    }
    SECTION("parity, group address not in the table")
    {
        const auto frame = toGroup(UnknownGroupAddress);
        check(answerTo(frame, parityError(frame, 6)), Answer::None, 0);
    }
    SECTION("check octet, unknown frame format (control field 0xB1)")
    {
        check(answerTo(checksumError(withChecksum({0xB1, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60, 0x80}))),
              Answer::None, 0);
    }
    SECTION("check octet, 7 characters to our individual address")
    {
        check(answerTo(checksumError(withChecksum({0xB0, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60}))),
              Answer::None, 0);
    }
    SECTION("check octet, extended frame of 8 characters (no TPCI) to our individual address")
    {
        check(answerTo(checksumError(extendedOf8Characters())), Answer::None, 0);
    }
    SECTION("check octet, 24 characters (standard frame above 23) to our individual address")
    {
        std::vector<uint8_t> frame = {0xB0, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x6F, 0x00};
        while (frame.size() < 23)
        {
            frame.push_back(0x55);
        }
        check(answerTo(checksumError(withChecksum(frame))), Answer::None, 0);
    }
}

TEST_CASE("bus acknowledge: the same locks for NAK as for ACK", "[rp2350][bus][ack][nak]")
{
    // Bus::handleTelegram(): no acknowledge if the link layer is not in normal mode, and none for a frame that is
    // only taken because the transport layer is off (KNX 03_02_02 2.4.2: only an addressed frame is acknowledged)
    SECTION("link layer off: no NAK")
    {
        Setup setup;
        setup.layerStatus = BCU_STATUS_TRANSPORT_LAYER;
        check(answerTo(checksumError(toIndividual(OwnAddress)), {}, setup), Answer::None, 0);
    }
    SECTION("transport layer off, foreign individual address: no NAK, not taken")
    {
        Setup setup;
        setup.layerStatus = BCU_STATUS_LINK_LAYER;
        check(answerTo(checksumError(toIndividual(ForeignAddress)), {}, setup), Answer::None, 0);
    }
    SECTION("transport layer off, own individual address: NAK, not taken")
    {
        Setup setup;
        setup.layerStatus = BCU_STATUS_LINK_LAYER;
        check(answerTo(checksumError(toIndividual(OwnAddress)), {}, setup), Answer::Nak, 0);
    }
}

TEST_CASE("bus acknowledge: correct frames as before", "[rp2350][bus][ack][nak]")
{
    // KNX 03_02_02 2.4.2 p. 39: a correct addressed frame gets an ACK; without resources no ACK (BUSY only if the
    // frame can be taken within 100 ms, the library sends none); 2.4.2 p. 39 recommends no acknowledge for a frame
    // above the own reception capabilities
    SECTION("addressed, buffer free: ACK, taken")
    {
        check(answerTo(toIndividual(OwnAddress)), Answer::Ack, 1);
    }
    SECTION("not addressed: none")
    {
        check(answerTo(toIndividual(ForeignAddress)), Answer::None, 0);
    }
    SECTION("unknown frame format (control field 0xB1): none")
    {
        check(answerTo(withChecksum({0xB1, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60, 0x80})), Answer::None,
              0);
    }
    SECTION("7 characters: none")
    {
        check(answerTo(withChecksum({0xB0, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60})), Answer::None, 0);
    }
    SECTION("extended frame of 8 characters (no TPCI): none")
    {
        check(answerTo(extendedOf8Characters()), Answer::None, 0);
    }
    SECTION("repetition of the frame still in the buffer: ACK, not taken again; another frame: none")
    {
        startBus();
        Peer peer;
        peer.attach();
        const auto frame = toIndividual(OwnAddress);
        const auto other = toGroup(GroupAddress);
        peer.send(sim::now() + 1000, frame);
        sim::advance(30000); // nobody takes the frame from the buffer
        REQUIRE(bus->telegramReceived());
        peer.send(sim::now() + 1000, repeated(frame));
        sim::advance(30000);
        peer.send(sim::now() + 1000, other);
        sim::advance(30000);
        REQUIRE(peer.sent.size() == 3);
        const TxFrame* repetition = peer.acknowledgeOf(peer.sent[1]);
        REQUIRE(repetition != nullptr);
        CHECK(repetition->chars[0].value == AckChar);
        CHECK(peer.acknowledgeOf(peer.sent[2]) == nullptr);
        CHECK(std::vector<uint8_t>(bus->telegram, bus->telegram + bus->telegramLen) == frame);
    }
}

TEST_CASE("bus acknowledge: an extended frame with a fault", "[rp2350][bus][ack][nak][lf]")
{
    // KNX 03_02_02 2.4.2 p. 38: an L_Data_Extended frame of 9 to 263 characters is checked like a standard frame
    const auto frame = extendedToUs(20);
#if SBLIB_MAX_APDU_LENGTH > 15
    SECTION("check octet: NAK")
    {
        check(answerTo(checksumError(frame)), Answer::Nak, 0);
    }
    SECTION("parity of character 10: NAK")
    {
        check(answerTo(frame, parityError(frame, 10)), Answer::Nak, 0);
    }
    SECTION("correct: ACK, taken")
    {
        check(answerTo(frame), Answer::Ack, 1);
    }
#else
    // With the maximum APDU length 15 the library ignores extended frames (above its reception capabilities)
    check(answerTo(checksumError(frame)), Answer::None, 0);
#endif
}
