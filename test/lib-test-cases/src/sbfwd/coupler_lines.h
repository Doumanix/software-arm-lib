/*
 * A line coupler of two TP ports between two lines of the bus line model, for the tests of TpPort and Forwarder
 *
 * The coupler 1.1.0 couples the main line (primary side, KNX 03_03_03 v02.01.01 2.4.2.4.5.1, p. 16) with the line 1.1
 * (secondary side). Each line is a Bus of its own with a BusLineModel: the main line is the bus of the BCU of a
 * Mask0701Fixture on timer16_1, so its frames for the own device reach the BCU; the line is a second Bus on timer32_0
 * without upper layers. A real coupler has two bus interfaces as well, one for each side. The two models run one
 * after the other, the main loop (Forwarder::loop, BcuBase::loop) between two runs, as on the device between two
 * interrupts. The tests see only public things: the frames and acknowledges on each line and the receive queue of
 * the bus of the BCU.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_SBFWD_COUPLER_LINES_H_
#define SBLIB_TEST_SBFWD_COUPLER_LINES_H_

#include "../knx/mask0701_fixture.h"

#include <bus_line_model.h>
#include <sbfwd/coupler_network_layer.h>
#include <sbfwd/forwarder.h>
#include <sbfwd/frame_queue.h>
#include <sbfwd/group_filter_table.h>
#include <sbfwd/tp_port.h>
#include <sblib/eib/bcu_const.h>
#include <sblib/eib/bus.h>
#include <sblib/eib/callback_bus.h>
#include <sblib/io_pin_names.h>
#include <sblib/timer.h>

#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace coupler_lines
{
    using Data = std::vector<uint8_t>;

    constexpr uint16_t COUPLER = 0x1100;       //!< 1.1.0, a line coupler (x.y.0, KNX 03_03_03 2.4.2.4.5.1, p. 16)
    constexpr uint16_t ON_MAIN_LINE = 0x1005;  //!< 1.0.5, a device on the main line
    constexpr uint16_t ON_LINE = 0x1107;       //!< 1.1.7, a device on the line of the coupler
    constexpr uint16_t ON_OTHER_LINE = 0x1207; //!< 1.2.7, a device on another line
    constexpr uint16_t BROADCAST = 0x0000;     //!< the broadcast address (KNX 03_03_03 2.2.3, p. 8)
    constexpr uint16_t GROUP_ROUTED = 0x0A01;  //!< 1/2/1, set in the filter table, not in the address table
    constexpr uint16_t GROUP_BLOCKED = 0x0A02; //!< 1/2/2, set nowhere

    // The frame (KNX 03_02_02 v01.03.03 2.2.4 Figure 30, p. 27): control field, source, destination, then the octet
    // of the address type, the hop count and the length
    constexpr uint8_t CONTROL_LOW_PRIORITY = 0xBC; //!< standard frame, not repeated, low priority (Figure 28, p. 26)
    //! the repeat flag of the control field, 0 in a repeated frame (Figure 28, p. 26)
    constexpr uint8_t CONTROL_NOT_REPEATED_Msk = 0x20;
    constexpr uint8_t NPCI_INDEX = 5;                //!< octet 5: address type, hop count, length
    constexpr uint8_t ADDRESS_TYPE_GROUP_Msk = 0x80; //!< octet 5 bit 7: group address or broadcast
    constexpr uint8_t HOP_COUNT_Pos = 4;             //!< octet 5 bits 6..4: hop count
    constexpr uint8_t HOP_COUNT_Msk = 0x70;
    constexpr uint8_t LENGTH_1 = 0x01; //!< octet 5 bits 3..0: one octet after the TPCI
    constexpr uint8_t BITS_PER_OCTET = 8;
    constexpr uint8_t HOP_COUNT_0 = 0;
    constexpr uint8_t HOP_COUNT_5 = 5;
    constexpr uint8_t HOP_COUNT_6 = 6;
    constexpr uint8_t HOP_COUNT_7 = 7;

    // TPCI and APCI (KNX 03_03_07 v02.01.01 2.1 Table 1, p. 8-10): the TPCI 000000b of T_Data_Group,
    // T_Data_Broadcast and T_Data_Individual, the APCI in its last two bits and the next octet
    constexpr uint8_t GROUP_VALUE_WRITE_HIGH = 0x00; //!< A_GroupValue_Write 0010b, with the value 1 below
    constexpr uint8_t GROUP_VALUE_WRITE_LOW = 0x81;
    constexpr uint8_t INDIVIDUAL_ADDRESS_READ_HIGH = 0x01; //!< A_IndividualAddress_Read 0100 000000b
    constexpr uint8_t INDIVIDUAL_ADDRESS_READ_LOW = 0x00;
    constexpr uint8_t INDIVIDUAL_ADDRESS_RESPONSE_LOW = 0x40; //!< A_IndividualAddress_Response 0101 000000b
    constexpr uint8_t DEVICE_DESCRIPTOR_READ_HIGH = 0x03;     //!< A_DeviceDescriptor_Read 1100 000000b, type 0
    constexpr uint8_t DEVICE_DESCRIPTOR_READ_LOW = 0x00;
    constexpr uint8_t DEVICE_DESCRIPTOR_RESPONSE_LOW = 0x40; //!< A_DeviceDescriptor_Response 1101 000000b, type 0
    constexpr uint8_t APCI_HIGH_INDEX = 6;                   //!< octet 6: TPCI and the high bits of the APCI
    constexpr uint8_t APCI_LOW_INDEX = 7;                    //!< octet 7: the low bits of the APCI
    constexpr uint8_t APCI_HIGH_Msk = 0x03;

    // The acknowledge characters of TP1 (KNX 03_02_02 v01.03.03 2.2.7 Figure 37, p. 32)
    constexpr uint8_t TP1_ACK = 0xCC;
    constexpr uint8_t TP1_NAK = 0x0C;
    constexpr uint8_t TP1_BUSY = 0xC0;

    constexpr uint64_t QUIET_LIMIT_US = 2000000; //!< a line must become quiet within this time
    //! The model wraps the counter of the second bus at 16 bits, as the one of the BCU: with 32 bits the line does
    //! not become quiet in the model; the bus of the BCU runs on a 16 bit timer
    constexpr uint32_t SECONDARY_TIMER_WIDTH = 16;

    /** A standard frame from @p source to @p destination with the hop count @p hopCount, then @p rest */
    inline Data frame(const uint16_t source, const uint16_t destination, const bool group, const uint8_t hopCount,
                      const Data& rest)
    {
        uint8_t npci = static_cast<uint8_t>((hopCount << HOP_COUNT_Pos) | LENGTH_1);
        if (group)
        {
            npci |= ADDRESS_TYPE_GROUP_Msk;
        }
        Data octets = {CONTROL_LOW_PRIORITY,
                       static_cast<uint8_t>(source >> BITS_PER_OCTET),
                       static_cast<uint8_t>(source),
                       static_cast<uint8_t>(destination >> BITS_PER_OCTET),
                       static_cast<uint8_t>(destination),
                       npci};
        octets.insert(octets.end(), rest.begin(), rest.end());
        return octets;
    }

    /** A_GroupValue_Write 1 from @p source to @p group with the hop count @p hopCount, without the check octet */
    inline Data groupWrite(const uint16_t source, const uint16_t group, const uint8_t hopCount = HOP_COUNT_6)
    {
        return frame(source, group, true, hopCount, {GROUP_VALUE_WRITE_HIGH, GROUP_VALUE_WRITE_LOW});
    }

    /** A_DeviceDescriptor_Read (T_Data_Individual) from @p source to @p destination, without the check octet */
    inline Data deviceDescriptorRead(const uint16_t source, const uint16_t destination)
    {
        return frame(source, destination, false, HOP_COUNT_6,
                     {DEVICE_DESCRIPTOR_READ_HIGH, DEVICE_DESCRIPTOR_READ_LOW});
    }

    /** A_IndividualAddress_Read (T_Data_Broadcast) from @p source, without the check octet */
    inline Data individualAddressRead(const uint16_t source)
    {
        return frame(source, BROADCAST, true, HOP_COUNT_6, {INDIVIDUAL_ADDRESS_READ_HIGH, INDIVIDUAL_ADDRESS_READ_LOW});
    }

    /** @p octets with the hop count @p hopCount, as the coupler routes it, and the check octet */
    inline Data routed(Data octets, const uint8_t hopCount)
    {
        octets[NPCI_INDEX] = static_cast<uint8_t>((octets[NPCI_INDEX] & ~HOP_COUNT_Msk) | (hopCount << HOP_COUNT_Pos));
        return BusLineModel::withChecksum(octets);
    }

    /** The frames with data that @p model decoded so far (an acknowledge is one octet) */
    inline std::vector<Data> dataFrames(const BusLineModel& model)
    {
        std::vector<Data> result;
        for (const BusLineModel::Frame& sent: model.sent())
        {
            if (sent.bytes.size() > 1)
            {
                result.push_back(sent.bytes);
            }
        }
        return result;
    }

    /** The acknowledge characters that @p model decoded so far, in their order */
    inline Data acknowledges(const BusLineModel& model)
    {
        Data result;
        for (const BusLineModel::Frame& sent: model.sent())
        {
            if (sent.bytes.size() == 1)
            {
                result.push_back(sent.bytes.front());
            }
        }
        return result;
    }

    /** The layer status of the second bus: link and transport layer on, as on the bus of a BCU */
    class LineCallback : public CallbackBus
    {
    public:
        void finishedSendingTelegram(bool /* successful */) override {}

        [[nodiscard]] uint8_t getLayerStatus() const override
        {
            return BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
        }
    };

    /** The bus of the line, begun with the address of the coupler */
    struct LineBus
    {
        explicit LineBus(CallbackBus& callback) :
            bus(nullptr, timer32_0, PIN_EIB_RX, PIN_EIB_TX, CAP0, TIMER_MATCH_MAT0, &callback)
        {
            bus.begin(COUPLER);
        }

        Bus bus;
    };

    /**
     * The coupler 1.1.0 between the main line and the line 1.1, with @p QueuePlaces places in each queue.
     * The filter table holds GROUP_ROUTED; the device object and the filter table are loaded.
     */
    template<uint8_t QueuePlaces>
    class CouplerLines
    {
    public:
        explicit CouplerLines(Mask0701Fixture& f) :
            f(f),
            line(callback),
            mainModel(*f.bcu->bus),
            lineModel(line.bus, LPC_TMR32B0, SECONDARY_TIMER_WIDTH),
            layer(filterTable),
            toPrimary(toPrimaryPlaces),
            toSecondary(toSecondaryPlaces),
            mainPort(*f.bcu->bus, PortSide::Primary, layer, OwnFrames::ToUpperLayers, toSecondary),
            linePort(line.bus, PortSide::Secondary, layer, OwnFrames::Discard, toPrimary),
            forwarder(layer, mainPort, linePort, toPrimary, toSecondary)
        {
            f.downloadTables();
            f.bcu->layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
            f.bcu->setOwnAddress(COUPLER);
            filterTable.set(GROUP_ROUTED, true);
            CouplerNetworkLayer::Parameters parameters;
            parameters.deviceObjectLoaded = true;
            parameters.filterTableLoaded = true;
            layer.setParameters(parameters);
            layer.setOwnAddress(COUPLER);
            mainPort.begin();
            linePort.begin();
            REQUIRE(mainModel.runUntilQuiet(QUIET_LIMIT_US));
            REQUIRE(lineModel.runUntilQuiet(QUIET_LIMIT_US));
        }

        /** A device on the main line sends @p octets (without the check octet), the main line runs until quiet */
        void onMainLine(const Data& octets) { transmit(mainModel, octets); }

        /** A device on the line sends @p octets (without the check octet), the line runs until quiet */
        void onLine(const Data& octets) { transmit(lineModel, octets); }

        /** The main loop once: the coupler first, then the BCU */
        void mainLoop()
        {
            forwarder.loop();
            f.bcu->loop();
        }

        /** Both lines run until they are quiet */
        void runLines()
        {
            REQUIRE(mainModel.runUntilQuiet(QUIET_LIMIT_US));
            REQUIRE(lineModel.runUntilQuiet(QUIET_LIMIT_US));
        }

        Mask0701Fixture& f;
        LineCallback callback;
        LineBus line;
        BusLineModel mainModel;
        BusLineModel lineModel;
        GroupFilterTable filterTable;
        CouplerNetworkLayer layer;
        QueuedFrame toPrimaryPlaces[QueuePlaces];
        QueuedFrame toSecondaryPlaces[QueuePlaces];
        FrameQueue toPrimary;
        FrameQueue toSecondary;
        TpPort mainPort;
        TpPort linePort;
        Forwarder forwarder;

    private:
        /**
         * The line of @p model runs until it is quiet, the frames of both lines are forgotten, then the device on the
         * line of @p model sends @p octets. The loop of the BCU may have paused its bus (memory write); the bus waits
         * for 50 quiet bit times before it receives again (state INIT of Bus).
         */
        void transmit(BusLineModel& model, const Data& octets)
        {
            REQUIRE(model.runUntilQuiet(QUIET_LIMIT_US));
            mainModel.clearSent();
            lineModel.clearSent();
            model.transmit(BusLineModel::withChecksum(octets));
            REQUIRE(model.runUntilQuiet(QUIET_LIMIT_US));
        }
    };
} // namespace coupler_lines

#endif /* SBLIB_TEST_SBFWD_COUPLER_LINES_H_ */
