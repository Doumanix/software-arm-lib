/*
 *  test_bus_extraaddr.cpp - Host tests of the additional physical addresses of the bus (CMake option
 *                           SBLIB_BUS_EXTRA_ADDRESSES of the sblib) on the simulated bus line: a frame to a set address
 *                           is taken and acknowledged like a frame to the own address (KNX 03_02_02 2.4.2).
 *
 *  Only built with the option (targets rp2350_bus_tests_extraaddr*). The other device is the model Peer of
 *  bus_test_support.h. Every case also checks the own address, so a case cannot pass because nothing is acknowledged.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "bus_test_support.h"

#include "sblib/eib/bus.h"
#include "sblib/eib/bus_const.h"
#include "sblib/eib/knx_tpdu.h"
#include "sblib/io_pin_names.h"

#include <cstdint>
#include <vector>

#include <hardware/gpio.h> // simulation: sim::

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace bustest;

#ifndef SBLIB_BUS_EXTRA_ADDRESSES
#error "test_bus_extraaddr.cpp needs SBLIB_BUS_EXTRA_ADDRESSES"
#endif

static_assert(SBLIB_BUS_EXTRA_ADDRESSES == 3, "the cases are written for three places");

namespace
{

    constexpr uint16_t EXTRA_0 = 0x1181;           // 1.1.129
    constexpr uint16_t EXTRA_1 = 0x1182;           // 1.1.130
    constexpr uint16_t EXTRA_2 = 0x1283;           // 1.2.131
    constexpr uint16_t UNSET = 0x1184;             // 1.1.132, no place holds it
    constexpr uint16_t BROADCAST = 0x0000;         // 0.0.0
    constexpr uint64_t FRAME_SPACING_US = 20000;   // from one remote frame to the next
    constexpr uint16_t FOREIGN_ADDRESS = 0x1201;   // 1.2.1, no device of ours
    constexpr uint16_t CHANGED_OWN_ADDRESS = 0x1234;
    constexpr uint16_t SENDER = 0x1102;            // 1.1.2, the other device
    constexpr uint8_t TPCI = T_CONNECT_PDU;        // content of the frames
    constexpr uint8_t TPCI_OTHER = T_DISCONNECT_PDU; // another content, so two frames differ

    // Control field (octet 0) and the octet with address type, hop count and length (octet 5; octet 6 of an extended
    // frame), KNX 03_02_02 2.2.2 (control field), 2.2.3 to 2.2.5 (address type, hop count, length), as used in
    // test_bus_receive.cpp. Bit 7 of the length octet is the address type: 0 individual, 1 group.
    constexpr uint8_t CTRL_STANDARD_SYSTEM = 0xB0;      // standard frame, system priority, not repeated
    constexpr uint8_t CTRL_STANDARD_LOW = 0xBC;         // standard frame, low priority, not repeated
    constexpr uint8_t CTRL_EXTENDED_LOW = 0x3C;         // extended frame, low priority, not repeated
    constexpr uint8_t LENGTH_INDIVIDUAL_HOP6 = 0x60;    // individual address, hop count 6, no APDU octets
    constexpr uint8_t EXT_FLAGS_INDIVIDUAL_HOP6 = 0x60; // extended frame octet 1: individual address, hop count 6
    constexpr uint8_t EXT_LENGTH_0 = 0x00;              // extended frame: no APDU octets after the TPCI octet
    constexpr uint8_t LENGTH_GROUP_HOP6_1 = 0xE1;       // group address, hop count 6, one APDU octet
    constexpr uint8_t APCI_GROUP_WRITE_HIGH = 0x00;     // GroupValueWrite, upper bits
    constexpr uint8_t APCI_GROUP_WRITE_VALUE_1 = 0x81;  // GroupValueWrite, value 1 in the lower bits
    constexpr uint8_t CHECKSUM_FAULT = 0x01;            // bit that is flipped in the check octet

    enum class Answer
    {
        None,
        Ack,
        Nak,
        Other,
    };

    struct Reaction
    {
        Answer answer = Answer::None;
        bool taken = false;
        std::vector<uint8_t> bytes; // the frame in Bus::telegram, empty if none
    };

    // Frame of 1.1.2 to an individual address (standard frame), with checksum
    std::vector<uint8_t> toIndividual(const uint16_t address, const uint8_t tpci = TPCI)
    {
        return withChecksum({CTRL_STANDARD_SYSTEM, static_cast<uint8_t>(SENDER >> 8),
                             static_cast<uint8_t>(SENDER & 0xff), static_cast<uint8_t>(address >> 8),
                             static_cast<uint8_t>(address & 0xff), LENGTH_INDIVIDUAL_HOP6, tpci});
    }

    // Frame of 1.1.2 to a group address or broadcast, with checksum
    std::vector<uint8_t> toGroup(const uint16_t address)
    {
        return withChecksum({CTRL_STANDARD_LOW, static_cast<uint8_t>(SENDER >> 8), static_cast<uint8_t>(SENDER & 0xff),
                             static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address & 0xff),
                             LENGTH_GROUP_HOP6_1, APCI_GROUP_WRITE_HIGH, APCI_GROUP_WRITE_VALUE_1});
    }

    std::vector<uint8_t> checksumError(std::vector<uint8_t> frame)
    {
        frame.back() ^= CHECKSUM_FAULT;
        return frame;
    }

    Answer answerOf(const TxFrame* ack)
    {
        if (ack == nullptr)
        {
            return Answer::None;
        }
        if (ack->chars.size() != 1 || !ack->chars[0].parityOk)
        {
            return Answer::Other;
        }
        if (ack->chars[0].value == SB_BUS_ACK)
        {
            return Answer::Ack;
        }
        if (ack->chars[0].value == SB_BUS_NACK)
        {
            return Answer::Nak;
        }
        return Answer::Other;
    }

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

    // The three places hold EXTRA_0, EXTRA_1 and EXTRA_2
    void setAll()
    {
        REQUIRE(bus->setExtraAddress(0, EXTRA_0));
        REQUIRE(bus->setExtraAddress(1, EXTRA_1));
        REQUIRE(bus->setExtraAddress(2, EXTRA_2));
    }

    // Peer sends the frames one after the other, the application takes nothing. Returns the answers to each
    // frame and what the bus holds at the end.
    struct Run
    {
        std::vector<Answer> answers;
        Reaction last;
    };

    constexpr uint8_t TL_ON = BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    constexpr uint8_t TL_OFF = BCU_STATUS_LINK_LAYER;

    Run sendFrames(const std::vector<std::vector<uint8_t>>& frames, const uint8_t layerStatus = TL_ON,
                   const bool consume = true)
    {
        callback.layerStatus = layerStatus;
        Peer peer;
        peer.attach();
        Consumer consumer;
        uint64_t t = sim::now() + REMOTE_START_DELAY_US;
        for (const auto& frame: frames)
        {
            peer.send(t, frame);
            t += FRAME_SPACING_US;
        }
        if (consume)
        {
            runMain(consumer, t - sim::now() + AFTER_FRAME_MARGIN_US);
        }
        else
        {
            sim::advance(t - sim::now() + AFTER_FRAME_MARGIN_US);
        }
        Run run;
        for (const auto& s: peer.sent)
        {
            run.answers.push_back(answerOf(peer.acknowledgeOf(s)));
        }
        if (consume)
        {
            run.last.taken = !consumer.received.empty();
        }
        else
        {
            run.last.taken = bus->telegramReceived();
        }
        if (consume && !consumer.received.empty())
        {
            run.last.bytes = consumer.received.back();
        }
        else if (bus->telegramReceived())
        {
            run.last.bytes.assign(bus->telegram, bus->telegram + bus->telegramLen);
        }
        return run;
    }

    // One frame on a fresh bus; the places are set by setup()
    template<class Setup>
    Reaction answerTo(const std::vector<uint8_t>& frame, Setup setup, const uint8_t layerStatus = TL_ON)
    {
        startBus();
        setup();
        const Run run = sendFrames({frame}, layerStatus);
        Reaction r = run.last;
        r.answer = run.answers[0];
        return r;
    }

    void check(const Reaction& r, const Answer answer, const bool taken)
    {
        INFO("answer " << name(r.answer) << ", expected " << name(answer));
        CHECK(r.answer == answer);
        CHECK(r.taken == taken);
    }

} // namespace

TEST_CASE("bus extra addresses: a frame to each set address is taken and acknowledged", "[rp2350][bus][extraaddr]")
{
    for (const uint16_t address: {EXTRA_0, EXTRA_1, EXTRA_2})
    {
        DYNAMIC_SECTION("address " << std::hex << address)
        {
            const auto frame = toIndividual(address);
            const auto r = answerTo(frame, setAll);
            check(r, Answer::Ack, true);
            CHECK(r.bytes == frame);
        }
    }
    // counter-check: the own address as before
    check(answerTo(toIndividual(OwnAddress), setAll), Answer::Ack, true);
}

TEST_CASE("bus extra addresses: each place works alone", "[rp2350][bus][extraaddr]")
{
    // a place is neither mixed up with another one nor left out of the loop: only the place that is set matches
    const std::vector<uint16_t> addresses = {EXTRA_0, EXTRA_1, EXTRA_2};
    for (uint8_t place = 0; place < 3; ++place)
    {
        DYNAMIC_SECTION("only place " << static_cast<int>(place))
        {
            for (uint8_t other = 0; other < 3; ++other)
            {
                const auto r = answerTo(toIndividual(addresses[other]),
                                        [&] { REQUIRE(bus->setExtraAddress(place, addresses[place])); });
                if (other == place)
                {
                    check(r, Answer::Ack, true);
                }
                else
                {
                    check(r, Answer::None, false);
                }
            }
        }
    }
}

TEST_CASE("bus extra addresses: an address that is not set is not taken and not acknowledged",
          "[rp2350][bus][extraaddr]")
{
    // transport layer on: not taken. Transport layer off: taken for the application, but not acknowledged
    // (KNX 03_02_02 2.4.2: only an addressed frame is acknowledged)
    check(answerTo(toIndividual(UNSET), setAll), Answer::None, false);
    check(answerTo(toIndividual(UNSET), setAll, TL_OFF), Answer::None, true);
    // counter-check: the same with the address set
    check(answerTo(toIndividual(UNSET), [] { setAll(); REQUIRE(bus->setExtraAddress(1, UNSET)); }), Answer::Ack,
          true);
    check(answerTo(toIndividual(UNSET), [] { setAll(); REQUIRE(bus->setExtraAddress(1, UNSET)); },
                   TL_OFF),
          Answer::Ack, true);
}

TEST_CASE("bus extra addresses: freeing a place takes effect", "[rp2350][bus][extraaddr]")
{
    startBus();
    setAll();
    const auto frame = toIndividual(EXTRA_1);
    Run run = sendFrames({frame});
    CHECK(run.answers[0] == Answer::Ack);

    CHECK(bus->setExtraAddress(1, 0));
    sim::advance(CHANGE_SETTLE_US);
    run = sendFrames({toIndividual(EXTRA_1, TPCI_OTHER)});
    CHECK(run.answers[0] == Answer::None);
    CHECK_FALSE(run.last.taken);

    // the other places are untouched
    run = sendFrames({toIndividual(EXTRA_0, TPCI_OTHER)});
    CHECK(run.answers[0] == Answer::Ack);
    run = sendFrames({toIndividual(EXTRA_2, TPCI_OTHER)});
    CHECK(run.answers[0] == Answer::Ack);

    // a place can be set again, also to another address
    CHECK(bus->setExtraAddress(1, UNSET));
    run = sendFrames({toIndividual(UNSET, TPCI_OTHER)});
    CHECK(run.answers[0] == Answer::Ack);
    run = sendFrames({toIndividual(EXTRA_1, TPCI)});
    CHECK(run.answers[0] == Answer::None);
}

TEST_CASE("bus extra addresses: a free place does not match the destination 0.0.0", "[rp2350][bus][extraaddr]")
{
    // all places are free at the start. Frame to the destination 0.0.0 as an individual frame (octet 5 bit 7 = 0)
    const auto toZero = toIndividual(BROADCAST);
    check(answerTo(toZero, [] {}), Answer::None, false);
    check(answerTo(toZero, [] {}, TL_OFF), Answer::None, true);
    // one place set, the others free
    check(answerTo(toZero, [] { REQUIRE(bus->setExtraAddress(1, EXTRA_1)); }), Answer::None, false);
    // a place freed again
    check(answerTo(toZero, [] { setAll(); REQUIRE(bus->setExtraAddress(0, 0)); REQUIRE(bus->setExtraAddress(1, 0)); }),
          Answer::None, false);
    // counter-check: the own address
    check(answerTo(toIndividual(OwnAddress), [] {}), Answer::Ack, true);
}

TEST_CASE("bus extra addresses: own address, group and broadcast as without the option", "[rp2350][bus][extraaddr]")
{
    SECTION("own address with all places set")
    {
        check(answerTo(toIndividual(OwnAddress), setAll), Answer::Ack, true);
    }
    SECTION("own address with all places free")
    {
        check(answerTo(toIndividual(OwnAddress), [] {}), Answer::Ack, true);
    }
    SECTION("known group address")
    {
        check(answerTo(toGroup(GroupAddress), setAll), Answer::Ack, true);
    }
    SECTION("group address with the number of an additional address is not an individual address")
    {
        // the frame is a group frame (octet 5 bit 7): the value of EXTRA_0 as group address is not known
        check(answerTo(toGroup(EXTRA_0), setAll), Answer::None, false);
        check(answerTo(toGroup(EXTRA_0), setAll, TL_OFF), Answer::None, true);
    }
    SECTION("broadcast")
    {
        check(answerTo(toGroup(BROADCAST), setAll), Answer::Ack, true);
        check(answerTo(toGroup(BROADCAST), [] {}), Answer::Ack, true);
    }
    SECTION("a frame to another address")
    {
        check(answerTo(toIndividual(FOREIGN_ADDRESS), setAll), Answer::None, false);
        check(answerTo(toIndividual(FOREIGN_ADDRESS), setAll, TL_OFF), Answer::None, true);
    }
}

TEST_CASE("bus extra addresses: the receive buffer in use gives the same answer as for the own address",
          "[rp2350][bus][extraaddr]")
{
    // The buffer holds a frame to the own address that nobody has taken. Bus::handleTelegram(): the next frame gets no
    // answer and is not taken (no LL_BUSY, see the comment there), its repetition is only acknowledged if it is the
    // frame in the buffer.
    for (const uint16_t target: {OwnAddress, EXTRA_0, EXTRA_2})
    {
        DYNAMIC_SECTION("target " << std::hex << target)
        {
            startBus();
            setAll();
            const auto first = toIndividual(OwnAddress, TPCI);
            const auto next = toIndividual(target, TPCI_OTHER);
            const Run run = sendFrames({first, next}, TL_ON, false);
            CHECK(run.answers[0] == Answer::Ack);
            CHECK(run.answers[1] == Answer::None);
            CHECK(run.last.bytes == first); // the buffer is unchanged
        }
    }
    SECTION("the repetition of the waiting frame to an additional address is acknowledged")
    {
        startBus();
        setAll();
        const auto first = toIndividual(EXTRA_1, TPCI);
        const Run run = sendFrames({first, repeated(first), repeated(toIndividual(EXTRA_1, TPCI_OTHER))},
                                   TL_ON, false);
        CHECK(run.answers[0] == Answer::Ack);
        CHECK(run.answers[1] == Answer::Ack);  // the repetition of the frame in the buffer
        CHECK(run.answers[2] == Answer::None); // another frame
        CHECK(run.last.bytes == first);
    }
}

TEST_CASE("bus extra addresses: a faulty frame to an additional address gets a NAK and is not taken",
          "[rp2350][bus][extraaddr]")
{
    // KNX 03_02_02 2.4.2 p. 39: a frame that is not correct gets a NAK from the addressed device, also with the
    // transport layer off; the faulty frame is not passed up
    for (const uint16_t target: {OwnAddress, EXTRA_0, EXTRA_1, EXTRA_2})
    {
        DYNAMIC_SECTION("check octet, target " << std::hex << target)
        {
            check(answerTo(checksumError(toIndividual(target)), setAll), Answer::Nak, false);
            check(answerTo(checksumError(toIndividual(target)), setAll, TL_OFF), Answer::Nak, false);
        }
    }
    SECTION("an address that is not set gets no NAK")
    {
        check(answerTo(checksumError(toIndividual(UNSET)), setAll), Answer::None, false);
        check(answerTo(checksumError(toIndividual(BROADCAST)), [] {}), Answer::None, false);
    }
}

TEST_CASE("bus extra addresses: an index outside the places is refused", "[rp2350][bus][extraaddr]")
{
    // The call returns false and changes nothing
    startBus();
    setAll();
    CHECK_FALSE(bus->setExtraAddress(SBLIB_BUS_EXTRA_ADDRESSES, UNSET));
    CHECK_FALSE(bus->setExtraAddress(SBLIB_BUS_EXTRA_ADDRESSES + 1, UNSET));
    CHECK_FALSE(bus->setExtraAddress(255, UNSET));
    // the places keep their addresses
    const Run kept = sendFrames(
            {toIndividual(EXTRA_0), toIndividual(EXTRA_1, TPCI_OTHER), toIndividual(EXTRA_2, TPCI_OTHER)});
    CHECK(kept.answers[0] == Answer::Ack);
    CHECK(kept.answers[1] == Answer::Ack);
    CHECK(kept.answers[2] == Answer::Ack);
    CHECK(bus->setExtraAddress(SBLIB_BUS_EXTRA_ADDRESSES - 1, UNSET)); // the last place is valid

    // the refused address is not acknowledged, the address of the last place is
    const Run run = sendFrames({toIndividual(UNSET), toIndividual(EXTRA_2, TPCI_OTHER)});
    CHECK(run.answers[0] == Answer::Ack);  // the last place now holds UNSET
    CHECK(run.answers[1] == Answer::None); // and no longer EXTRA_2
    CHECK(bus->setExtraAddress(0, EXTRA_0));
    // counter-check: the own address
    check(answerTo(toIndividual(OwnAddress), [] {}), Answer::Ack, true);
}

TEST_CASE("bus extra addresses: setting the own address does not change the places", "[rp2350][bus][extraaddr]")
{
    startBus();
    setAll();
    bus->setOwnAddress(CHANGED_OWN_ADDRESS);
    const Run run = sendFrames(
            {toIndividual(EXTRA_0), toIndividual(CHANGED_OWN_ADDRESS, TPCI_OTHER), toIndividual(OwnAddress)});
    CHECK(run.answers[0] == Answer::Ack);
    CHECK(run.answers[1] == Answer::Ack);
    CHECK(run.answers[2] == Answer::None); // the old own address is not ours any more
}

#if SBLIB_MAX_APDU_LENGTH > 15
TEST_CASE("bus extra addresses: an extended frame to an additional address", "[rp2350][bus][extraaddr]")
{
    // L_Data_Extended (KNX 03_02_02 2.2.5): destination in octets 4 and 5, the address type is octet 1 bit 7
    const auto extendedTo = [](const uint16_t address)
    {
        return withChecksum({CTRL_EXTENDED_LOW, EXT_FLAGS_INDIVIDUAL_HOP6, static_cast<uint8_t>(SENDER >> 8),
                             static_cast<uint8_t>(SENDER & 0xff), static_cast<uint8_t>(address >> 8),
                             static_cast<uint8_t>(address & 0xff), EXT_LENGTH_0, TPCI});
    };
    check(answerTo(extendedTo(EXTRA_2), setAll), Answer::Ack, true);
    check(answerTo(extendedTo(UNSET), setAll), Answer::None, false);
    check(answerTo(extendedTo(BROADCAST), [] {}), Answer::None, false);
    check(answerTo(checksumError(extendedTo(EXTRA_0)), setAll), Answer::Nak, false);
    // counter-check: the own address
    check(answerTo(extendedTo(OwnAddress), setAll), Answer::Ack, true);
}
#endif
