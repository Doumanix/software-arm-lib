/*
 * Tests of SystemBTransport with the coupler services (build option SBLIB_SYSTEMB_COUPLER_SERVICES): the response to
 * A_NetworkParameter_Read of the object type of the router object (KNX 03_05_01 v01.10.01 4.5.2.2 p. 90) is a
 * broadcast with the priority system, the hop count 7 if the request had 7, else the Network Layer parameter, and
 * goes out on the way of the request. The device has two ways, the TP line and a tunnel, and the router object as
 * object 8. Runs in the host test of the core with the coupler services (systemb-coupler-test_x64).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_fixture.h"
#include "systemb_transport_fixture.h"
#include <sblib/eib/systemb/transport.h>
#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBTransportFixture;

namespace
{
    // the octet with the address type and the hop count of a standard frame (KNX 03_02_02 v01.03.03 2.2.4): the hop
    // count in bit 6..4
    constexpr uint8_t HOP_COUNT_Pos = 4;
    constexpr uint8_t HOP_COUNT_Msk = 0x70;
    constexpr uint8_t HOP_COUNT_7 = 7;
    constexpr uint8_t HOP_COUNT_0 = 0;
    /// the Network Layer parameter hop_count of the lib (03_03_03 2.3; LPDU_HOP_COUNT_DEFAULT in knx_lpdu.h)
    constexpr uint8_t HOP_COUNT_NETWORK_LAYER = 6;

    // A_NetworkParameter_Read and _Response of PID_OBJECT_TYPE of the router object (KNX 03_03_07 v02.01.01 3.2.6
    // Figures 15 and 16, APCI 03DAh and 03DBh; 03_05_01 4.5.2.2): object_type 0006h, PID 1, test_info 00h; the
    // test_result is the object type
    constexpr uint8_t NETWORK_PARAMETER_APCI_HIGH = 0x03;
    constexpr uint8_t NETWORK_PARAMETER_TPCI = T_DATA_BROADCAST | NETWORK_PARAMETER_APCI_HIGH;
    constexpr uint8_t NETWORK_PARAMETER_READ = 0xDA;
    constexpr uint8_t NETWORK_PARAMETER_RESPONSE = 0xDB;
    constexpr uint8_t ROUTER_TYPE_HIGH = 0x00;
    constexpr uint8_t ROUTER_TYPE_LOW = 0x06;
    constexpr uint8_t PID_OBJECT_TYPE_ID = 1;
    constexpr uint8_t TEST_INFO = 0x00;
    constexpr uint8_t OTHER_TEST_INFO = 0x01;

    /// A_NetworkParameter_Read of the object type of the router object with @p testInfo
    Frame networkParameterReadApdu(const uint8_t testInfo)
    {
        return {NETWORK_PARAMETER_TPCI, NETWORK_PARAMETER_READ, ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW, PID_OBJECT_TYPE_ID,
                testInfo};
    }

    /// The broadcast frame @p frame with the hop count @p hopCount
    Frame withHopCount(Frame frame, const uint8_t hopCount)
    {
        frame[ADDRESS_TYPE_OCTET] =
                static_cast<uint8_t>((frame[ADDRESS_TYPE_OCTET] & ~HOP_COUNT_Msk) | (hopCount << HOP_COUNT_Pos));
        return frame;
    }

    /// The response of the device: the same service parameters and the test_result 0006h, with @p hopCount
    Frame networkParameterResponse(const uint8_t hopCount)
    {
        const Frame response = broadcastFrame(OWN_ADDRESS, {NETWORK_PARAMETER_TPCI, NETWORK_PARAMETER_RESPONSE,
                                                            ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW, PID_OBJECT_TYPE_ID,
                                                            TEST_INFO, ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW});
        return withHopCount(response, hopCount);
    }

    /** The core with the router object, the transport with the own address OWN_ADDRESS and the two ways */
    struct RouterTransportFixture
    {
        uint8_t mirror[systemBServicesFixture::SIZE] = {};
        systemBServicesFixture::MirrorPersist persist;
        SystemBStore store{systemBServicesFixture::LAYOUT, mirror, &persist};
        LinkHost host{store};
        SystemBProperties properties{store, host, systemBServicesFixture::VALUE_OFFSETS};
        systemBServicesFixture::RouterObjects router{properties};
        SystemBServices services{store, router.list, host, systemBServicesFixture::ROUTER_MASK_VERSION};
        SystemBTransport transport{services};
        FakeLink tpLine;
        FakeLink tunnel;

        RouterTransportFixture()
        {
            setMillis(0);
            transport.setOwnAddress(OWN_ADDRESS);
            transport.begin();
        }

        /// The broadcast A_NetworkParameter_Read with @p testInfo and @p hopCount comes over the way @p link
        void receive(FakeLink& link, const uint8_t testInfo, const uint8_t hopCount)
        {
            const Frame request = broadcastFrame(CLIENT_ADDRESS, networkParameterReadApdu(testInfo));
            const Frame frame = withHopCount(request, hopCount);
            transport.process(link, frame.data(), static_cast<TelegramLength>(frame.size()));
        }
    };
} // namespace

// 03_05_01 4.5.2.2: hop_count_type 7 in the request gives 7 in the response, another one the Network Layer parameter
// (03_03_03 v02.01.01 2.4.1)
TEST_CASE("SystemBTransport answers A_NetworkParameter_Read with the hop count of the request", "[systemb][transport]"
                                                                                                "[coupler]")
{
    RouterTransportFixture core;

    SECTION("hop count 7: the response has 7")
    {
        core.receive(core.tpLine, TEST_INFO, HOP_COUNT_7);
        REQUIRE(core.tpLine.sent == std::vector<Frame>{networkParameterResponse(HOP_COUNT_7)});
    }

    SECTION("hop count 0: the response has the Network Layer parameter")
    {
        core.receive(core.tpLine, TEST_INFO, HOP_COUNT_0);
        REQUIRE(core.tpLine.sent == std::vector<Frame>{networkParameterResponse(HOP_COUNT_NETWORK_LAYER)});
    }

    SECTION("hop count 6: the response has the Network Layer parameter")
    {
        core.receive(core.tpLine, TEST_INFO, HOP_COUNT_NETWORK_LAYER);
        REQUIRE(core.tpLine.sent == std::vector<Frame>{networkParameterResponse(HOP_COUNT_NETWORK_LAYER)});
    }
}

// 03_05_01 4.5.2.2: the response is transmitted on the Medium Interface on which the request has arrived
TEST_CASE("SystemBTransport answers A_NetworkParameter_Read on the way of the request", "[systemb][transport][coupler]")
{
    RouterTransportFixture core;

    SECTION("over the tunnel")
    {
        core.receive(core.tunnel, TEST_INFO, HOP_COUNT_0);
        REQUIRE(core.tunnel.sent == std::vector<Frame>{networkParameterResponse(HOP_COUNT_NETWORK_LAYER)});
        REQUIRE(core.tpLine.sent.empty());
    }

    SECTION("over the TP line")
    {
        core.receive(core.tpLine, TEST_INFO, HOP_COUNT_0);
        REQUIRE(core.tpLine.sent == std::vector<Frame>{networkParameterResponse(HOP_COUNT_NETWORK_LAYER)});
        REQUIRE(core.tunnel.sent.empty());
    }
}

// 03_05_01 4.5.2.2: with a test_info other than 00h the coupler shall not react
TEST_CASE("SystemBTransport ignores A_NetworkParameter_Read with another test_info", "[systemb][transport][coupler]")
{
    RouterTransportFixture core;
    core.receive(core.tpLine, OTHER_TEST_INFO, HOP_COUNT_7);
    REQUIRE(core.tpLine.sent.empty());
    REQUIRE(core.tunnel.sent.empty());
    REQUIRE(core.tpLine.discarded == 1);
}
