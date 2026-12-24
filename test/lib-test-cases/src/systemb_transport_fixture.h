/*
 * Fixture of the tests of SystemBTransport, the transport layer of the System B core without a BCU: the core of
 * systemb_services_fixture.h with a host of its own, the transport and two ways of the device (the TP line and a
 * tunnel) that record the frames they send. The frames are TP standard frames without the checksum (KNX 03_02_02
 * v01.03.03 2.2.4), the TPDU behind the length octet (KNX 03_03_04 v01.02.03 2, Figure 3, page 6).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef TEST_LIB_TEST_CASES_SYSTEMB_TRANSPORT_FIXTURE_H_
#define TEST_LIB_TEST_CASES_SYSTEMB_TRANSPORT_FIXTURE_H_

#include "systemb_services_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/host.h>
#include <sblib/eib/systemb/management_link.h>
#include <sblib/eib/systemb/properties.h>
#include <sblib/eib/systemb/property_object_list.h>
#include <sblib/eib/systemb/services.h>
#include <sblib/eib/systemb/store.h>
#include <sblib/eib/systemb/transport.h>
#include <sblib/timer.h>
#include <cstdint>
#include <initializer_list>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace systemBTransportFixture
{
    using Frame = std::vector<uint8_t>;

    // individual addresses: the device 10.0.0, the client 10.0.1 and a second client 10.0.2
    constexpr uint16_t OWN_ADDRESS = 0xA000;
    constexpr uint16_t CLIENT_ADDRESS = 0xA001;
    constexpr uint16_t OTHER_CLIENT_ADDRESS = 0xA002;

    // control field of a standard frame, not repeated (03_02_02 2.2.4): priority system and low in bit 3..2
    constexpr uint8_t CONTROL_SYSTEM = 0xB0;
    constexpr uint8_t CONTROL_LOW = 0xBC;
    // octet 5 of a standard frame: address type in bit 7 (individual 0, group 1), hop count 6 in bit 6..4, the
    // length of the TPDU behind the TPCI octet in bit 3..0 (03_02_02 2.2.4)
    constexpr uint8_t ADDRESS_TYPE_OCTET = 5;
    constexpr uint8_t ADDRESS_TYPE_GROUP = 0x80;
    constexpr uint8_t INDIVIDUAL_HOP_COUNT_6 = 0x60;
    constexpr uint8_t BITS_PER_OCTET = 8;

    // TPCI of the TPDU (03_03_04 Figure 3, page 6); the sequence number in bit 5..2
    constexpr uint8_t T_DATA_INDIVIDUAL = 0x00;
    constexpr uint8_t T_DATA_BROADCAST = 0x00;
    constexpr uint8_t T_CONNECT = 0x80;
    constexpr uint8_t T_DISCONNECT = 0x81;
    constexpr uint8_t SEQUENCE_NUMBER_Pos = 2;
    constexpr uint8_t T_DATA_CONNECTED = 0x40;
    constexpr uint8_t T_ACK = 0xC2;

    /// TPCI of T_Data_Connected with the sequence number @p sequence
    constexpr uint8_t tDataConnected(const uint8_t sequence)
    {
        return static_cast<uint8_t>(T_DATA_CONNECTED | (sequence << SEQUENCE_NUMBER_Pos));
    }

    /// TPCI of T_ACK with the sequence number @p sequence
    constexpr uint8_t tAck(const uint8_t sequence)
    {
        return static_cast<uint8_t>(T_ACK | (sequence << SEQUENCE_NUMBER_Pos));
    }

    // A_DeviceDescriptor_Read of the type 0 and its response with the mask version 07B0h (KNX 03_03_07 v02.01.01
    // 3.4.2.1 Figures 36, 38, the APCI codes in Table 1): the upper 2 bits of the APCI are in the TPCI octet
    constexpr uint8_t DEVICE_DESCRIPTOR_APCI_HIGH = 0x03;
    constexpr uint8_t DEVICE_DESCRIPTOR_READ_TYPE_0 = 0x00;
    constexpr uint8_t DEVICE_DESCRIPTOR_RESPONSE_TYPE_0 = 0x40;
    constexpr uint8_t MASK_VERSION_HIGH = 0x07;
    constexpr uint8_t MASK_VERSION_LOW = 0xB0;

    // time limits and repetitions of the transport layer (03_03_04 4, page 16)
    constexpr uint32_t CONNECTION_TIMEOUT_MS = 6000;
    constexpr uint32_t ACKNOWLEDGE_TIMEOUT_MS = 3000;
    constexpr uint8_t MAX_REP_COUNT = 3;

    /// A standard frame from @p source to the individual address @p destination with the TPDU @p tpdu
    inline Frame individualFrame(const uint8_t control, const uint16_t source, const uint16_t destination,
                                 const Frame& tpdu)
    {
        Frame frame = {control,
                       static_cast<uint8_t>(source >> BITS_PER_OCTET),
                       static_cast<uint8_t>(source),
                       static_cast<uint8_t>(destination >> BITS_PER_OCTET),
                       static_cast<uint8_t>(destination),
                       static_cast<uint8_t>(INDIVIDUAL_HOP_COUNT_6 | (tpdu.size() - 1))};
        frame.insert(frame.end(), tpdu.begin(), tpdu.end());
        return frame;
    }

    /// A T_Connect, T_Disconnect or T_ACK from @p source to @p destination with the priority system
    inline Frame controlFrame(const uint16_t source, const uint16_t destination, const uint8_t tpci)
    {
        return individualFrame(CONTROL_SYSTEM, source, destination, {tpci});
    }

    /// A_DeviceDescriptor_Read of the type 0 from @p source to the device with the TPCI @p tpci, priority low
    inline Frame descriptorRead(const uint16_t source, const uint8_t tpci)
    {
        return individualFrame(CONTROL_LOW, source, OWN_ADDRESS,
                               {static_cast<uint8_t>(tpci | DEVICE_DESCRIPTOR_APCI_HIGH),
                                DEVICE_DESCRIPTOR_READ_TYPE_0});
    }

    /// The response of the device to descriptorRead(), with the priority of the request
    inline Frame descriptorResponse(const uint16_t destination, const uint8_t tpci)
    {
        return individualFrame(CONTROL_LOW, OWN_ADDRESS, destination,
                               {static_cast<uint8_t>(tpci | DEVICE_DESCRIPTOR_APCI_HIGH),
                                DEVICE_DESCRIPTOR_RESPONSE_TYPE_0, MASK_VERSION_HIGH, MASK_VERSION_LOW});
    }

    /** A way of the device: records the frames it sends and the received frames it released */
    class FakeLink final : public ManagementLink
    {
    public:
        bool send(const uint8_t* lpdu, const TelegramLength length) override
        {
            sent.emplace_back(lpdu, lpdu + length);
            return takesFrames;
        }

        void discardReceived() override { discarded++; }

        std::vector<Frame> sent;
        int discarded = 0;
        bool takesFrames = true; //!< the result of send()
    };

    // A_IndividualAddress_Write, _Read and _Response (KNX 03_03_07 3.2.2 Figure 9, 3.2.3 Figures 10, 11, the APCI
    // codes in Table 1): T_Data_Broadcast, the upper 2 bits of the APCI in the TPCI octet
    constexpr uint8_t INDIVIDUAL_ADDRESS_WRITE_APCI_HIGH = 0x00;
    constexpr uint8_t INDIVIDUAL_ADDRESS_WRITE_APCI_LOW = 0xC0;
    constexpr uint8_t INDIVIDUAL_ADDRESS_READ_APCI_HIGH = 0x01;
    constexpr uint8_t INDIVIDUAL_ADDRESS_READ_APCI_LOW = 0x00;
    constexpr uint8_t INDIVIDUAL_ADDRESS_RESPONSE_APCI_LOW = 0x40;
    /// The new individual address 1.1.7 of A_IndividualAddress_Write
    constexpr uint16_t WRITTEN_ADDRESS = 0x1107;

    /// The APDU of A_IndividualAddress_Read (Figure 10)
    inline Frame individualAddressReadApdu()
    {
        return {INDIVIDUAL_ADDRESS_READ_APCI_HIGH, INDIVIDUAL_ADDRESS_READ_APCI_LOW};
    }

    /// The APDU of A_IndividualAddress_Response (Figure 11)
    inline Frame individualAddressResponseApdu()
    {
        return {INDIVIDUAL_ADDRESS_READ_APCI_HIGH, INDIVIDUAL_ADDRESS_RESPONSE_APCI_LOW};
    }

    /// The APDU of A_IndividualAddress_Write of WRITTEN_ADDRESS (Figure 9)
    inline Frame individualAddressWriteApdu()
    {
        return {INDIVIDUAL_ADDRESS_WRITE_APCI_HIGH, INDIVIDUAL_ADDRESS_WRITE_APCI_LOW,
                static_cast<uint8_t>(WRITTEN_ADDRESS >> BITS_PER_OCTET), static_cast<uint8_t>(WRITTEN_ADDRESS)};
    }

    // A_IndividualAddressSerialNumber_Read, _Response and _Write (KNX 03_03_07 3.2.4 Figures 12, 13, 3.2.5 Figure
    // 14, the APCI codes in Table 1): the upper 2 bits of the APCI are in the TPCI octet
    constexpr uint8_t SERIAL_NUMBER_APCI_HIGH = 0x03;
    constexpr uint8_t SERIAL_NUMBER_READ_APCI_LOW = 0xDC;
    constexpr uint8_t SERIAL_NUMBER_RESPONSE_APCI_LOW = 0xDD;
    constexpr uint8_t SERIAL_NUMBER_WRITE_APCI_LOW = 0xDE;
    constexpr uint8_t SERIAL_NUMBER_SIZE = 6;
    constexpr uint8_t SERIAL_NUMBER_TPCI = T_DATA_BROADCAST | SERIAL_NUMBER_APCI_HIGH;

    /// The serial number of the device in the test, PID_SERIAL_NUMBER of the device object: manufacturer code 013Ah in
    /// the first 2 octets as in serial_number.h, the 4 octets behind it are a value of the test
    constexpr uint8_t OWN_SERIAL_NUMBER[SERIAL_NUMBER_SIZE] = {0x01, 0x3A, 0x12, 0x34, 0x56, 0x78};
    /// The serial number of another device: the last octet differs
    constexpr uint8_t OTHER_SERIAL_NUMBER[SERIAL_NUMBER_SIZE] = {0x01, 0x3A, 0x12, 0x34, 0x56, 0x79};
    /// The new individual address 1.1.5 of A_IndividualAddressSerialNumber_Write
    constexpr uint16_t NEW_ADDRESS = 0x1105;
    /// The domain address of the response (TP has none, 0000h) and the reserved octets
    constexpr uint8_t RESERVED_OCTET = 0x00;
    constexpr uint16_t BROADCAST_ADDRESS = 0x0000;

    /// The APDU of A_IndividualAddressSerialNumber_Read with the serial number @p serial (Figure 12)
    inline Frame serialNumberReadApdu(const uint8_t* serial)
    {
        Frame apdu = {SERIAL_NUMBER_TPCI, SERIAL_NUMBER_READ_APCI_LOW};
        apdu.insert(apdu.end(), serial, serial + SERIAL_NUMBER_SIZE);
        return apdu;
    }

    /// The APDU of A_IndividualAddressSerialNumber_Response with OWN_SERIAL_NUMBER (Figure 13)
    inline Frame serialNumberResponseApdu()
    {
        Frame apdu = {SERIAL_NUMBER_TPCI, SERIAL_NUMBER_RESPONSE_APCI_LOW};
        apdu.insert(apdu.end(), OWN_SERIAL_NUMBER, OWN_SERIAL_NUMBER + SERIAL_NUMBER_SIZE);
        apdu.insert(apdu.end(), {RESERVED_OCTET, RESERVED_OCTET, RESERVED_OCTET, RESERVED_OCTET});
        return apdu;
    }

    /// The APDU of A_IndividualAddressSerialNumber_Write of NEW_ADDRESS with the serial number @p serial and the 4
    /// reserved octets (Figure 14)
    inline Frame serialNumberWriteApdu(const uint8_t* serial)
    {
        Frame apdu = {SERIAL_NUMBER_TPCI, SERIAL_NUMBER_WRITE_APCI_LOW};
        apdu.insert(apdu.end(), serial, serial + SERIAL_NUMBER_SIZE);
        apdu.insert(apdu.end(), {static_cast<uint8_t>(NEW_ADDRESS >> BITS_PER_OCTET), static_cast<uint8_t>(NEW_ADDRESS),
                                 RESERVED_OCTET, RESERVED_OCTET, RESERVED_OCTET, RESERVED_OCTET});
        return apdu;
    }

    /// A broadcast frame from @p source with the priority system and the TPDU @p tpdu (03_02_02 2.2.4)
    inline Frame broadcastFrame(const uint16_t source, const Frame& tpdu)
    {
        Frame frame = individualFrame(CONTROL_SYSTEM, source, BROADCAST_ADDRESS, tpdu);
        frame[ADDRESS_TYPE_OCTET] |= ADDRESS_TYPE_GROUP;
        return frame;
    }

    /** Host of the test: keeps the load states in the store, records a new individual address and answers whether
     *  its link is idle; the rest of the device is not used */
    class LinkHost final : public SystemBHost
    {
    public:
        explicit LinkHost(SystemBStore& store) :
            store(store)
        {}

        uint8_t loadState(const uint8_t objectIdx) const override { return store.loadState(objectIdx); }

        uint8_t storeLoadState(const uint8_t objectIdx, const uint8_t state) override
        {
            REQUIRE(store.setLoadState(objectIdx, state));
            return state;
        }

        bool applicationLoaded() const override { return false; }

        void userMemoryWriteFailed() const override {}

        bool programmingMode() override { return programming; }

        bool setProgrammingMode(const bool /* newMode */) override { return false; }

        void requestRestart(const RestartType /* type */) override {}

        uint8_t ramValue(const SystemBRamValue /* value */) const override { return 0; }

        void setRamValue(const SystemBRamValue /* value */, const uint8_t /* octet */) override {}

        bool readTable(uint8_t /* objectIdx */, uint32_t /* offset */, uint8_t* /* buffer */,
                       uint32_t /* length */) override
        {
            return false;
        }

        void setOwnAddress(const uint16_t address) override
        {
            ownAddress = address;
            addressWrites++;
        }

        bool linkIdle() override
        {
            linkQuestions++;
            return idle;
        }

        SystemBStore& store;
        uint16_t ownAddress = OWN_ADDRESS;
        int addressWrites = 0;
        int linkQuestions = 0;
        bool idle = true;         //!< the answer of linkIdle()
        bool programming = false; //!< the answer of programmingMode()
    };

    /** The core, the transport with the own address OWN_ADDRESS at the time 0 and the two ways */
    struct TransportFixture
    {
        uint8_t mirror[systemBServicesFixture::SIZE] = {};
        systemBServicesFixture::MirrorPersist persist;
        SystemBStore store{systemBServicesFixture::LAYOUT, mirror, &persist};
        LinkHost host{store};
        SystemBProperties properties{store, host, systemBServicesFixture::VALUE_OFFSETS};
        PropertyObjectList list{properties.objects(), SystemBProperties::OBJECT_COUNT};
        SystemBServices services{store, properties, list, host, systemBServicesFixture::MASK_VERSION};
        SystemBTransport transport{services};
        FakeLink tpLine;
        FakeLink tunnel;

        TransportFixture()
        {
            setMillis(0);
            REQUIRE(store.write(systemBServicesFixture::START + systemBServicesFixture::SERIAL_NUMBER_OFFSET,
                                OWN_SERIAL_NUMBER, sizeof(OWN_SERIAL_NUMBER)));
            transport.setOwnAddress(OWN_ADDRESS);
            transport.begin();
        }

        /// The frame @p frame comes over the way @p link
        void receive(FakeLink& link, const Frame& frame)
        {
            transport.process(link, frame.data(), static_cast<TelegramLength>(frame.size()));
        }

        /// The time goes on by @p ms, then the loop of the transport runs
        void wait(const uint32_t ms)
        {
            setMillis(millis() + ms);
            transport.loop();
        }

        /// Opens the connection of CLIENT_ADDRESS over the way @p link; the T_Connect has no response
        void connect(FakeLink& link)
        {
            receive(link, controlFrame(CLIENT_ADDRESS, OWN_ADDRESS, T_CONNECT));
            REQUIRE(transport.directConnection());
            REQUIRE(transport.connectedTo() == CLIENT_ADDRESS);
        }
    };
} // namespace systemBTransportFixture

#endif /* TEST_LIB_TEST_CASES_SYSTEMB_TRANSPORT_FIXTURE_H_ */
