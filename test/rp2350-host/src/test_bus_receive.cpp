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

#include <algorithm>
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

    /**
     * Read access to the private member Bus::rx_error: an explicit template instantiation may name a
     * private member, so the test reads the error flags without a change of bus.h.
     */
    using RxErrorMember = uint16_t Bus::*;
    RxErrorMember rxErrorMember();

    template<RxErrorMember Member>
    struct RxErrorAccess
    {
        friend RxErrorMember rxErrorMember() { return Member; }
    };

    template struct RxErrorAccess<&Bus::rx_error>;

    // All data and parity bits d us late: received and acknowledged; returns whether RX_TIMING_ERROR_SPIKE was set
    bool receivedWithTimingError(const int d)
    {
        uint16_t rxError = RX_OK;
        const auto sample = [&rxError](const uint64_t t0)
        {
            // Bus::handleTelegram() clears rx_error when it takes the telegram: read it after the stop bit of the
            // last character, before the end of the telegram (2 bit times + 30 us)
            const uint64_t lastChar = t0 + (toUs.size() - 1) * RemoteCharUs;
            sim::atHardware(endOfStop(lastChar) + 50, [&rxError]() { rxError = bus.get()->*rxErrorMember(); });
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
    // runs 2 us ahead here (preset at the start bit, see "later than the KNX window"): 37 us early is the last edge
    // inside the tolerance.
    checkReceived(receiveWith(toUs, dataBits(-20)));
    checkReceived(receiveWith(toUs, dataBits(-37)));
}

TEST_CASE("bus jitter: bit edges outside the window are rejected, the bus recovers", "[rp2350][bus][jitter]")
{
    // >= 69 us late: the edge belongs to the next bit (BIT_WAIT_TIME). More than 35 us early (38 us with the timer
    // 2 us ahead, see "up to 35 us early") there are two limits: after a 0 bit RECV_BITS_OF_BYTE ignores the edge
    // (BIT_TIME - 35, section "only after 0 bits"), after 1 bits it lies before BIT_WAIT_TIME of the bit before and
    // belongs to that one (also in "all bits"). Each gives a wrong character, parity or checksum fails.
    SECTION("all bits 70 us late")
    {
        checkRejected(receiveWith(toUs, dataBits(70)));
    }
    SECTION("all bits 38 us early")
    {
        checkRejected(receiveWith(toUs, dataBits(-38)));
    }
    SECTION("38 us early only after 0 bits, the edges after 1 bits on time")
    {
        checkRejected(receiveWith(toUs, afterZeroBit(toUs, -38)));
    }
}

TEST_CASE("bus jitter: a bit edge later than the KNX window is accepted and marked as a timing error",
          "[rp2350][bus][jitter]")
{
    // KNX 03_02_02 1.2.2.8, Figure 22 p. 18: the edge of bit n is accepted from n bit times - 7 us to n bit times
    // + 33 us. RECV_BITS_OF_BYTE marks a later edge with RX_TIMING_ERROR_SPIKE (BIT_OFFSET_MAX); rx_error is not part
    // of `valid` (Bus::handleTelegram()), so the telegram is still taken and acknowledged, edges up to 66 us late
    // belong to their bit. At the start bit bus.cpp presets its timer with 2 us for its processing
    // (RECV_WAIT_FOR_STARTBIT_OR_TELEND), which takes no time in the simulation: here the mark starts 2 us early,
    // at +32 us, so the last edge checked inside the window is +31 us. Early edges are taken down to 35 us early
    // without a mark (see "up to 35 us early"): the lower limit of the window (-7 us) shows no behaviour.
    SECTION("all bits 31 us late: inside the window, not marked")
    {
        CHECK_FALSE(receivedWithTimingError(31));
    }
    SECTION("all bits 34 us late: outside the window, marked")
    {
        CHECK(receivedWithTimingError(34));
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

TEST_CASE("bus jitter: a longer pause between characters ends the telegram after 2 bit times + 30 us",
          "[rp2350][bus][jitter]")
{
    // MAX_INTER_CHAR_TIME = 2 bit times + STARTBIT_OFFSET_MAX (30 us) after the stop bit
    // (STARTBIT_OFFSET_MAX); RECV_BITS_OF_BYTE sets the timeout to MAX_INTER_CHAR_TIME - 1, so a start
    // bit 30 us late already comes after the end of the telegram (STARTBIT_OFFSET_MAX: "<=30 us ... ok").
    SECTION("20 us longer: one telegram")
    {
        checkReceived(receiveWith(toUs, secondCharacter(20)));
    }
    SECTION("40 us longer: the telegram is split and rejected")
    {
        checkRejected(receiveWith(toUs, secondCharacter(40)));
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
    // object), length 1 (only our individual address) none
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

namespace
{

    // Answers like AddrTablesSYSTEMB (sblib/src/eib/addr_tablesSYSTEMB.cpp) for a table that knows GroupAddress from
    // count 1 on: a count of 2 octets (big endian, without the individual address), count 0 has no index
    class SystemBAddrTables : public AddrTables
    {
    public:
        SystemBAddrTables() : AddrTables(2, 0) {}

        int indexOfAddr(const int addr) override
        {
            if (addr == GroupAddress && ((countOctets[0] << 8) | countOctets[1]) >= 1)
            {
                return 1;
            }
            return -1;
        }
        bool readAssocTable(uint32_t, uint8_t*, uint32_t) override { return false; }
        bool readAddrTable(const uint32_t offset, uint8_t* buffer, const uint32_t length) override
        {
            // the table holds only its count
            if (offset + length > sizeof(countOctets))
            {
                return false;
            }
            std::copy_n(countOctets + offset, length, buffer);
            return true;
        }

        uint8_t countOctets[2] = {};
    };

} // namespace

TEST_CASE("bus acknowledge: a table with a 2 octet count of 0 accepts all group addresses", "[rp2350][bus][ack]")
{
    // KNX 03_05_01 4.16.3.3.1 as above, with a table that answers like the SYSTEMB table (SystemBAddrTables, not the
    // class itself): indexOfAddr() finds no index for count 0 and the count has 2 octets. The bus takes it from
    // tableLength() (Bus::handleTelegram()), so count 1 (first octet 0) accepts only the known group address
    constexpr uint8_t UnknownGroupAddress = GroupAddress + 1;
    const auto unknownGroupWrite = withChecksum({0xBC, 0x11, 0x02, 0x00, UnknownGroupAddress, 0xE1, 0x00, 0x81});
    struct Case
    {
        uint16_t count;
        bool taken;
    };
    for (const auto& c: {Case{0, true}, Case{1, false}})
    {
        DYNAMIC_SECTION("count " << c.count)
        {
            startBus();
            SystemBAddrTables systemBTables;
            systemBTables.countOctets[0] = static_cast<uint8_t>(c.count >> 8);
            systemBTables.countOctets[1] = static_cast<uint8_t>(c.count & 0xff);
            bus->setAddressTable(&systemBTables);
            Peer peer;
            peer.attach();
            Consumer consumer;
            peer.send(sim::now() + 1000, unknownGroupWrite);
            peer.send(sim::now() + 60000, remoteGroupWrite());
            runMain(consumer, 120000);
            bus->setAddressTable(&addrTables);
            REQUIRE(peer.sent.size() == 2);
            CHECK((peer.acknowledgeOf(peer.sent[0]) != nullptr) == c.taken);
            CHECK(peer.acknowledgeOf(peer.sent[1]) != nullptr);
            size_t received = 1;
            if (c.taken)
            {
                received = 2;
            }
            CHECK(consumer.received.size() == received);
        }
    }
}

