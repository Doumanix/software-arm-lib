/*
 * Tests of SystemBTransport, the transport layer of the System B core over the ways of the device (KNX 03_03_04
 * v01.02.03: events 5.2 page 18, actions 5.3 pages 19 and 20, Style 3 5.4.3 page 24, time limits 4 page 16). The
 * device has two ways, the TP line and a tunnel; the client 10.0.1 reads the device descriptor (KNX 03_03_07
 * v02.01.01 3.4.2.1) connectionless or over the connection. Runs in the host test of the core without the BCU.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_transport_fixture.h"
#include <sblib/eib/systemb/transport.h>
#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBTransportFixture;

namespace
{
    // the first T_Data_Connected of each side of a connection has the sequence number 0 (action A1)
    constexpr uint8_t FIRST_SEQUENCE = 0;

    /// The way gets nothing more to send
    void requireNothingSent(const FakeLink& link, const size_t framesBefore)
    {
        REQUIRE(link.sent.size() == framesBefore);
    }

    /// The client asks over the connection; the T_ACK goes back at once, the response with the next loop
    void requestOverConnection(TransportFixture& core, FakeLink& link)
    {
        core.receive(link, descriptorRead(CLIENT_ADDRESS, tDataConnected(FIRST_SEQUENCE)));
        REQUIRE(link.sent.back() == controlFrame(OWN_ADDRESS, CLIENT_ADDRESS, tAck(FIRST_SEQUENCE)));
        core.transport.loop();
        REQUIRE(link.sent.back() == descriptorResponse(CLIENT_ADDRESS, tDataConnected(FIRST_SEQUENCE)));
    }
} // namespace

TEST_CASE("SystemBTransport answers a connectionless request over its way", "[systemb][transport]")
{
    TransportFixture core;

    SECTION("over the tunnel")
    {
        core.receive(core.tunnel, descriptorRead(CLIENT_ADDRESS, T_DATA_INDIVIDUAL));
        REQUIRE(core.tunnel.sent == std::vector<Frame>{descriptorResponse(CLIENT_ADDRESS, T_DATA_INDIVIDUAL)});
        REQUIRE(core.tpLine.sent.empty());
        REQUIRE(core.tunnel.discarded == 1);
    }

    SECTION("over the TP line")
    {
        core.receive(core.tpLine, descriptorRead(CLIENT_ADDRESS, T_DATA_INDIVIDUAL));
        REQUIRE(core.tpLine.sent == std::vector<Frame>{descriptorResponse(CLIENT_ADDRESS, T_DATA_INDIVIDUAL)});
        REQUIRE(core.tunnel.sent.empty());
        REQUIRE(core.tpLine.discarded == 1);
    }

    SECTION("over the TP line while a connection is open over the tunnel")
    {
        core.connect(core.tunnel);
        core.receive(core.tpLine, descriptorRead(OTHER_CLIENT_ADDRESS, T_DATA_INDIVIDUAL));
        REQUIRE(core.tpLine.sent == std::vector<Frame>{descriptorResponse(OTHER_CLIENT_ADDRESS, T_DATA_INDIVIDUAL)});
        REQUIRE(core.tunnel.sent.empty());
    }
}

TEST_CASE("SystemBTransport keeps the connection on the way of its T_Connect", "[systemb][transport]")
{
    TransportFixture core;
    core.connect(core.tunnel);

    // E04: A2 sends the T_ACK, the response follows as T_Data_Connected (E15 in OPEN_IDLE: A7), only over the tunnel
    requestOverConnection(core, core.tunnel);
    REQUIRE(core.tunnel.sent.size() == 2);
    REQUIRE(core.tpLine.sent.empty());

    // E08: the T_ACK of the client ends the wait, the connection stays open and nothing is repeated
    core.receive(core.tunnel, controlFrame(CLIENT_ADDRESS, OWN_ADDRESS, tAck(FIRST_SEQUENCE)));
    core.wait(ACKNOWLEDGE_TIMEOUT_MS);
    REQUIRE(core.tunnel.sent.size() == 2);
    REQUIRE(core.transport.directConnection());
}

TEST_CASE("SystemBTransport treats the partner over another way as another partner", "[systemb][transport]")
{
    TransportFixture core;
    core.connect(core.tunnel);

    SECTION("T_Connect: T_Disconnect back over its way, the connection stays (E01, A10)")
    {
        core.receive(core.tpLine, controlFrame(CLIENT_ADDRESS, OWN_ADDRESS, T_CONNECT));
        REQUIRE(core.tpLine.sent == std::vector<Frame>{controlFrame(OWN_ADDRESS, CLIENT_ADDRESS, T_DISCONNECT)});
        REQUIRE(core.tpLine.discarded == 1);
        REQUIRE(core.transport.connectedTo() == CLIENT_ADDRESS);

        // the connection goes on over the tunnel, its response is not sent over the way of the last frame
        requestOverConnection(core, core.tunnel);
        REQUIRE(core.tpLine.sent.size() == 1);
    }

    SECTION("T_Data_Connected is ignored (E07, A0)")
    {
        core.receive(core.tpLine, descriptorRead(CLIENT_ADDRESS, tDataConnected(FIRST_SEQUENCE)));
        core.transport.loop();
        REQUIRE(core.tpLine.sent.empty());
        REQUIRE(core.tunnel.sent.empty());
        REQUIRE(core.tpLine.discarded == 1);

        // the sequence number 0 is still the next one of the connection (E04)
        requestOverConnection(core, core.tunnel);
    }

    SECTION("T_Disconnect is ignored (E03, A0)")
    {
        core.receive(core.tpLine, controlFrame(CLIENT_ADDRESS, OWN_ADDRESS, T_DISCONNECT));
        REQUIRE(core.transport.directConnection());
        REQUIRE(core.tpLine.sent.empty());
        REQUIRE(core.tunnel.sent.empty());
    }

    SECTION("T_ACK is ignored (E10, A0)")
    {
        core.receive(core.tunnel, descriptorRead(CLIENT_ADDRESS, tDataConnected(FIRST_SEQUENCE)));
        core.transport.loop();
        const size_t tunnelFrames = core.tunnel.sent.size();
        core.receive(core.tpLine, controlFrame(CLIENT_ADDRESS, OWN_ADDRESS, tAck(FIRST_SEQUENCE)));

        // the response waits for its T_ACK, it is repeated over the tunnel (E17, A9)
        core.wait(ACKNOWLEDGE_TIMEOUT_MS);
        REQUIRE(core.tunnel.sent.size() == tunnelFrames + 1);
        REQUIRE(core.tunnel.sent.back() == descriptorResponse(CLIENT_ADDRESS, tDataConnected(FIRST_SEQUENCE)));
        REQUIRE(core.tpLine.sent.empty());
    }
}

TEST_CASE("SystemBTransport answers the T_Connect of another address over its way", "[systemb][transport]")
{
    // E01 with source_address != connection_address, the same over any way
    TransportFixture core;
    core.connect(core.tunnel);
    core.receive(core.tpLine, controlFrame(OTHER_CLIENT_ADDRESS, OWN_ADDRESS, T_CONNECT));
    REQUIRE(core.tpLine.sent == std::vector<Frame>{controlFrame(OWN_ADDRESS, OTHER_CLIENT_ADDRESS, T_DISCONNECT)});
    REQUIRE(core.tunnel.sent.empty());
    REQUIRE(core.transport.connectedTo() == CLIENT_ADDRESS);
}

TEST_CASE("SystemBTransport ends the connection with its way", "[systemb][transport]")
{
    TransportFixture core;
    core.connect(core.tunnel);

    SECTION("the way of the connection ends: no frame, the waiting response is dropped")
    {
        core.receive(core.tunnel, descriptorRead(CLIENT_ADDRESS, tDataConnected(FIRST_SEQUENCE)));
        const size_t tunnelFrames = core.tunnel.sent.size();
        core.transport.linkEnded(core.tunnel);
        REQUIRE_FALSE(core.transport.directConnection());

        core.wait(CONNECTION_TIMEOUT_MS);
        requireNothingSent(core.tunnel, tunnelFrames);
        REQUIRE(core.tpLine.sent.empty());

        // a new connection over the TP line
        core.connect(core.tpLine);
        requestOverConnection(core, core.tpLine);
        requireNothingSent(core.tunnel, tunnelFrames);
    }

    SECTION("another way ends: the connection stays")
    {
        core.transport.linkEnded(core.tpLine);
        REQUIRE(core.transport.directConnection());
        requestOverConnection(core, core.tunnel);
    }
}

TEST_CASE("SystemBTransport time limits and repetitions over the way of the connection", "[systemb][transport]")
{
    TransportFixture core;
    core.connect(core.tunnel);

    SECTION("connection timeout: T_Disconnect over the way of the connection (E16, A6)")
    {
        core.wait(CONNECTION_TIMEOUT_MS);
        REQUIRE(core.tunnel.sent == std::vector<Frame>{controlFrame(OWN_ADDRESS, CLIENT_ADDRESS, T_DISCONNECT)});
        REQUIRE(core.tpLine.sent.empty());
        REQUIRE_FALSE(core.transport.directConnection());
    }

    SECTION("no T_ACK: max_rep_count repetitions, then T_Disconnect (E17, A9; E18, A6)")
    {
        requestOverConnection(core, core.tunnel);
        const Frame response = core.tunnel.sent.back();
        for (uint8_t repetition = 0; repetition < MAX_REP_COUNT; repetition++)
        {
            core.wait(ACKNOWLEDGE_TIMEOUT_MS);
            REQUIRE(core.tunnel.sent.back() == response);
        }
        core.wait(ACKNOWLEDGE_TIMEOUT_MS);
        REQUIRE(core.tunnel.sent.back() == controlFrame(OWN_ADDRESS, CLIENT_ADDRESS, T_DISCONNECT));
        REQUIRE_FALSE(core.transport.directConnection());
        REQUIRE(core.tpLine.sent.empty());
    }
}

TEST_CASE("SystemBTransport sends a connection control frame again over the same way", "[systemb][transport]")
{
    // a frame that the way didn't take is repeated at once like on the TP line (TLayer4: 3 repetitions)
    TransportFixture core;
    core.connect(core.tunnel);
    core.tpLine.takesFrames = false;
    core.receive(core.tpLine, controlFrame(OTHER_CLIENT_ADDRESS, OWN_ADDRESS, T_CONNECT));
    const Frame disconnect = controlFrame(OWN_ADDRESS, OTHER_CLIENT_ADDRESS, T_DISCONNECT);
    REQUIRE(core.tpLine.sent == std::vector<Frame>(1 + MAX_REP_COUNT, disconnect));
    REQUIRE(core.tunnel.sent.empty());
}

TEST_CASE("SystemBTransport answers a broadcast over its way", "[systemb][transport]")
{
    // A_IndividualAddressSerialNumber_Read and _Write (KNX 03_03_07 3.2.4, 3.2.5) go to SystemBServices
    TransportFixture core;
    core.connect(core.tpLine);

    SECTION("the response to the read goes over the way of the request")
    {
        core.receive(core.tunnel, broadcastFrame(CLIENT_ADDRESS, serialNumberReadApdu(OWN_SERIAL_NUMBER)));
        REQUIRE(core.tunnel.sent == std::vector<Frame>{broadcastFrame(OWN_ADDRESS, serialNumberResponseApdu())});
        REQUIRE(core.tpLine.sent.empty());
        REQUIRE(core.tunnel.discarded == 1);
    }

    SECTION("the write gives the host the new address and has no response")
    {
        core.receive(core.tunnel, broadcastFrame(CLIENT_ADDRESS, serialNumberWriteApdu(OWN_SERIAL_NUMBER)));
        REQUIRE(core.host.ownAddress == NEW_ADDRESS);
        REQUIRE(core.tunnel.sent.empty());
        REQUIRE(core.tpLine.sent.empty());
    }
}

TEST_CASE("SystemBTransport answers A_IndividualAddress_Read over its way", "[systemb][transport]")
{
    // KNX 03_03_07 3.2.3: in programming mode, a T_Data_Broadcast with the priority system
    TransportFixture core;
    core.host.programming = true;
    core.receive(core.tunnel, broadcastFrame(CLIENT_ADDRESS, individualAddressReadApdu()));
    REQUIRE(core.tunnel.sent == std::vector<Frame>{broadcastFrame(OWN_ADDRESS, individualAddressResponseApdu())});
    REQUIRE(core.tpLine.sent.empty());
}

TEST_CASE("SystemBTransport takes only T_Data_Broadcast at 0000h", "[systemb][transport]")
{
    // KNX 03_03_04 Figure 3 (page 6): T_Data_Broadcast has the transport control bits 7..2 000000b and the address
    // type group; a frame to 0000h with other bits is dropped before the services see it
    TransportFixture core;
    core.host.programming = true;

    SECTION("A_IndividualAddress_Read with a sequence number in the TPCI octet")
    {
        Frame frame = broadcastFrame(CLIENT_ADDRESS, individualAddressReadApdu());
        frame[LPDU_STANDARD_TPCI_INDEX] |= tDataConnected(1);
        core.receive(core.tunnel, frame);
    }

    SECTION("A_IndividualAddress_Write with the TPCI bit 7 set")
    {
        Frame frame = broadcastFrame(CLIENT_ADDRESS, individualAddressWriteApdu());
        frame[LPDU_STANDARD_TPCI_INDEX] |= T_CONNECT;
        core.receive(core.tunnel, frame);
    }

    SECTION("A_IndividualAddressSerialNumber_Read with a sequence number in the TPCI octet")
    {
        Frame frame = broadcastFrame(CLIENT_ADDRESS, serialNumberReadApdu(OWN_SERIAL_NUMBER));
        frame[LPDU_STANDARD_TPCI_INDEX] |= tDataConnected(1);
        core.receive(core.tunnel, frame);
    }

    SECTION("A_IndividualAddress_Read with the address type individual")
    {
        core.receive(core.tunnel,
                     individualFrame(CONTROL_SYSTEM, CLIENT_ADDRESS, BROADCAST_ADDRESS, individualAddressReadApdu()));
    }

    REQUIRE(core.tunnel.sent.empty());
    REQUIRE(core.host.addressWrites == 0);
    REQUIRE(core.tunnel.discarded == 1);
}

TEST_CASE("SystemBTransport drops frames it doesn't process", "[systemb][transport]")
{
    TransportFixture core;

    SECTION("shorter than its length field")
    {
        Frame frame = descriptorRead(CLIENT_ADDRESS, T_DATA_INDIVIDUAL);
        frame.pop_back();
        core.receive(core.tunnel, frame);
    }

    SECTION("a group telegram: the core has no group objects")
    {
        Frame frame = descriptorRead(CLIENT_ADDRESS, T_DATA_INDIVIDUAL);
        frame[ADDRESS_TYPE_OCTET] |= ADDRESS_TYPE_GROUP;
        core.receive(core.tunnel, frame);
    }

    REQUIRE(core.tunnel.sent.empty());
    REQUIRE(core.tunnel.discarded == 1);
}
