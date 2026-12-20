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

    constexpr uint16_t Extra0 = 0x1181;       // 1.1.129
    constexpr uint16_t Extra1 = 0x1182;       // 1.1.130
    constexpr uint16_t Extra2 = 0x1283;       // 1.2.131
    constexpr uint16_t Unset = 0x1184;        // 1.1.132, no place holds it
    constexpr uint16_t Broadcast = 0x0000;    // 0.0.0
    constexpr uint8_t Tpci = 0x80;            // T_Connect
    constexpr uint8_t TpciOther = 0x81;       // another content, so two frames differ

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
    std::vector<uint8_t> toIndividual(const uint16_t address, const uint8_t tpci = Tpci)
    {
        return withChecksum({0xB0, 0x11, 0x02, static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address & 0xff),
                             0x60, tpci});
    }

    // Frame of 1.1.2 to a group address or broadcast, with checksum
    std::vector<uint8_t> toGroup(const uint16_t address)
    {
        return withChecksum({0xBC, 0x11, 0x02, static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address & 0xff),
                             0xE1, 0x00, 0x81});
    }

    std::vector<uint8_t> checksumError(std::vector<uint8_t> frame)
    {
        frame.back() ^= 0x01;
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

    // The three places hold Extra0, Extra1 and Extra2
    void setAll()
    {
        REQUIRE(bus->setExtraAddress(0, Extra0));
        REQUIRE(bus->setExtraAddress(1, Extra1));
        REQUIRE(bus->setExtraAddress(2, Extra2));
    }

    // Peer sends the frames one after the other, the application takes nothing. Returns the answers to each
    // frame and what the bus holds at the end.
    struct Run
    {
        std::vector<Answer> answers;
        Reaction last;
    };

    constexpr uint8_t TlOn = BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    constexpr uint8_t TlOff = BCU_STATUS_LINK_LAYER;

    Run sendFrames(const std::vector<std::vector<uint8_t>>& frames, const uint8_t layerStatus = TlOn,
                   const bool consume = true)
    {
        callback.layerStatus = layerStatus;
        Peer peer;
        peer.attach();
        Consumer consumer;
        uint64_t t = sim::now() + 1000;
        for (const auto& f: frames)
        {
            peer.send(t, f);
            t += 20000;
        }
        if (consume)
        {
            runMain(consumer, t - sim::now() + 20000);
        }
        else
        {
            sim::advance(t - sim::now() + 20000);
        }
        Run run;
        for (const auto& s: peer.sent)
        {
            run.answers.push_back(answerOf(peer.acknowledgeOf(s)));
        }
        run.last.taken = consume ? !consumer.received.empty() : bus->telegramReceived();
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
    Reaction answerTo(const std::vector<uint8_t>& frame, Setup setup, const uint8_t layerStatus = TlOn)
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
    for (const uint16_t address: {Extra0, Extra1, Extra2})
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
    const std::vector<uint16_t> addresses = {Extra0, Extra1, Extra2};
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
    check(answerTo(toIndividual(Unset), setAll), Answer::None, false);
    check(answerTo(toIndividual(Unset), setAll, TlOff), Answer::None, true);
    // counter-check: the same with the address set
    check(answerTo(toIndividual(Unset), [] { setAll(); REQUIRE(bus->setExtraAddress(1, Unset)); }), Answer::Ack,
          true);
    check(answerTo(toIndividual(Unset), [] { setAll(); REQUIRE(bus->setExtraAddress(1, Unset)); },
                   TlOff),
          Answer::Ack, true);
}

TEST_CASE("bus extra addresses: freeing a place takes effect", "[rp2350][bus][extraaddr]")
{
    startBus();
    setAll();
    const auto frame = toIndividual(Extra1);
    Run run = sendFrames({frame});
    CHECK(run.answers[0] == Answer::Ack);
    CHECK(bus->extraAddress(1) == Extra1);

    CHECK(bus->setExtraAddress(1, 0));
    CHECK(bus->extraAddress(1) == 0);
    sim::advance(30000);
    run = sendFrames({toIndividual(Extra1, TpciOther)});
    CHECK(run.answers[0] == Answer::None);
    CHECK_FALSE(run.last.taken);

    // the other places are untouched
    run = sendFrames({toIndividual(Extra0, TpciOther)});
    CHECK(run.answers[0] == Answer::Ack);
    run = sendFrames({toIndividual(Extra2, TpciOther)});
    CHECK(run.answers[0] == Answer::Ack);

    // a place can be set again, also to another address
    CHECK(bus->setExtraAddress(1, Unset));
    run = sendFrames({toIndividual(Unset, TpciOther)});
    CHECK(run.answers[0] == Answer::Ack);
    run = sendFrames({toIndividual(Extra1, Tpci)});
    CHECK(run.answers[0] == Answer::None);
}

TEST_CASE("bus extra addresses: a free place does not match the destination 0.0.0", "[rp2350][bus][extraaddr]")
{
    // all places are free at the start. Frame to the destination 0.0.0 as an individual frame (octet 5 bit 7 = 0)
    const auto toZero = toIndividual(Broadcast);
    check(answerTo(toZero, [] {}), Answer::None, false);
    check(answerTo(toZero, [] {}, TlOff), Answer::None, true);
    // one place set, the others free
    check(answerTo(toZero, [] { REQUIRE(bus->setExtraAddress(1, Extra1)); }), Answer::None, false);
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
        // the frame is a group frame (octet 5 bit 7): the value of Extra0 as group address is not known
        check(answerTo(toGroup(Extra0), setAll), Answer::None, false);
        check(answerTo(toGroup(Extra0), setAll, TlOff), Answer::None, true);
    }
    SECTION("broadcast")
    {
        check(answerTo(toGroup(Broadcast), setAll), Answer::Ack, true);
        check(answerTo(toGroup(Broadcast), [] {}), Answer::Ack, true);
    }
    SECTION("a frame to another address")
    {
        check(answerTo(toIndividual(0x1201), setAll), Answer::None, false);
        check(answerTo(toIndividual(0x1201), setAll, TlOff), Answer::None, true);
    }
}

TEST_CASE("bus extra addresses: the receive buffer in use gives the same answer as for the own address",
          "[rp2350][bus][extraaddr]")
{
    // The buffer holds a frame to the own address that nobody has taken. Bus::handleTelegram(): the next frame gets no
    // answer and is not taken (no LL_BUSY, see the comment there), its repetition is only acknowledged if it is the
    // frame in the buffer.
    for (const uint16_t target: {OwnAddress, Extra0, Extra2})
    {
        DYNAMIC_SECTION("target " << std::hex << target)
        {
            startBus();
            setAll();
            const auto first = toIndividual(OwnAddress, Tpci);
            const auto next = toIndividual(target, TpciOther);
            const Run run = sendFrames({first, next}, TlOn, false);
            CHECK(run.answers[0] == Answer::Ack);
            CHECK(run.answers[1] == Answer::None);
            CHECK(run.last.bytes == first); // the buffer is unchanged
        }
    }
    SECTION("the repetition of the waiting frame to an additional address is acknowledged")
    {
        startBus();
        setAll();
        const auto first = toIndividual(Extra1, Tpci);
        const Run run = sendFrames({first, repeated(first), repeated(toIndividual(Extra1, TpciOther))},
                                   TlOn, false);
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
    for (const uint16_t target: {OwnAddress, Extra0, Extra1, Extra2})
    {
        DYNAMIC_SECTION("check octet, target " << std::hex << target)
        {
            check(answerTo(checksumError(toIndividual(target)), setAll), Answer::Nak, false);
            check(answerTo(checksumError(toIndividual(target)), setAll, TlOff), Answer::Nak, false);
        }
    }
    SECTION("an address that is not set gets no NAK")
    {
        check(answerTo(checksumError(toIndividual(Unset)), setAll), Answer::None, false);
        check(answerTo(checksumError(toIndividual(Broadcast)), [] {}), Answer::None, false);
    }
}

TEST_CASE("bus extra addresses: an index outside the places is refused", "[rp2350][bus][extraaddr]")
{
    // The call returns false and changes nothing; extraAddress() of such an index is 0
    startBus();
    setAll();
    CHECK_FALSE(bus->setExtraAddress(SBLIB_BUS_EXTRA_ADDRESSES, Unset));
    CHECK_FALSE(bus->setExtraAddress(SBLIB_BUS_EXTRA_ADDRESSES + 1, Unset));
    CHECK_FALSE(bus->setExtraAddress(255, Unset));
    CHECK(bus->extraAddress(0) == Extra0);
    CHECK(bus->extraAddress(1) == Extra1);
    CHECK(bus->extraAddress(2) == Extra2);
    CHECK(bus->extraAddress(SBLIB_BUS_EXTRA_ADDRESSES) == 0);
    CHECK(bus->extraAddress(255) == 0);
    CHECK(bus->setExtraAddress(SBLIB_BUS_EXTRA_ADDRESSES - 1, Unset)); // the last place is valid

    // the refused address is not acknowledged, the address of the last place is
    const Run run = sendFrames({toIndividual(Unset), toIndividual(Extra2, TpciOther)});
    CHECK(run.answers[0] == Answer::Ack);  // the last place now holds Unset
    CHECK(run.answers[1] == Answer::None); // and no longer Extra2
    CHECK(bus->setExtraAddress(0, Extra0));
    // counter-check: the own address
    check(answerTo(toIndividual(OwnAddress), [] {}), Answer::Ack, true);
}

TEST_CASE("bus extra addresses: setting the own address does not change the places", "[rp2350][bus][extraaddr]")
{
    startBus();
    setAll();
    bus->setOwnAddress(0x1234);
    CHECK(bus->extraAddress(0) == Extra0);
    const Run run = sendFrames({toIndividual(Extra0), toIndividual(0x1234, TpciOther), toIndividual(OwnAddress)});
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
        return withChecksum({0x3C, 0x60, 0x11, 0x02, static_cast<uint8_t>(address >> 8),
                             static_cast<uint8_t>(address & 0xff), 0x00, 0x80});
    };
    check(answerTo(extendedTo(Extra2), setAll), Answer::Ack, true);
    check(answerTo(extendedTo(Unset), setAll), Answer::None, false);
    check(answerTo(extendedTo(Broadcast), [] {}), Answer::None, false);
    check(answerTo(checksumError(extendedTo(Extra0)), setAll), Answer::Nak, false);
    // counter-check: the own address
    check(answerTo(extendedTo(OwnAddress), setAll), Answer::Ack, true);
}
#endif
