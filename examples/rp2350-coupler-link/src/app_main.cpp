/*
 * rp2350-coupler-link - build check of the forwarding core sbfwd and the TP port sbfwd_tp on the RP2350.
 *
 * A BCU1 on the bus of the sblib is the main line of a line coupler (primary side); the line (secondary side) has a
 * Bus of its own. Built only, not run on a device: the RP2350 has one bus so far, so the bus of the line is never
 * begun and its port gets no frames. The program links the whole interrupt path of a coupler, so the RAM check after
 * linking can follow it.
 *
 * Uses the main() of the sblib: setup() once, then bcu.loop() and loop() or loop_noapp(). The forwarding runs in
 * both; the TP ports hold the received frames, so the BCU sees only its own ones also when its loop runs first.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sbfwd/coupler_network_layer.h"
#include "sbfwd/forwarder.h"
#include "sbfwd/frame_queue.h"
#include "sbfwd/group_filter_table.h"
#include "sbfwd/tp_port.h"
#include "sblib/eib/bus.h"
#include "sblib/eib/callback_bus.h"
#include "sblib/eibBCU1.h"
#include "sblib/io_pin_names.h"
#include "sblib/ram_function.h"
#include "sblib/timer.h"

#include <cstdint>

namespace
{
    constexpr int MANUFACTURER = 0x04;   //!< Jung, as rp2350-knx-bcu1
    constexpr int DEVICE_TYPE = 0x2060;  //!< as rp2350-knx-bcu1
    constexpr int APP_VERSION = 1;
    constexpr uint8_t QUEUE_PLACES = 8; //!< frames that wait for each port

    /** The layer status of the bus of the line: link and transport layer on. The bus interrupt calls it: RAM. */
    class LineCallback : public CallbackBus
    {
    public:
        SBLIB_RAM_FUNCTION void finishedSendingTelegram(bool /* successful */) override {}

        [[nodiscard]] SBLIB_RAM_FUNCTION uint8_t getLayerStatus() const override
        {
            return BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
        }
    };

    BCU1 bcu;
    LineCallback lineCallback;
    Bus lineBus(nullptr, timer32_0, PIN_EIB_RX, PIN_EIB_TX, CAP0, TIMER_MATCH_MAT0, &lineCallback);

    GroupFilterTable filterTable;
    CouplerNetworkLayer layer(filterTable);
    QueuedFrame toPrimaryPlaces[QUEUE_PLACES];
    QueuedFrame toSecondaryPlaces[QUEUE_PLACES];
    FrameQueue toPrimary(toPrimaryPlaces);
    FrameQueue toSecondary(toSecondaryPlaces);
    TpPort mainPort(*bcu.bus, PortSide::Primary, layer, OwnFrames::ToUpperLayers, toSecondary);
    TpPort linePort(lineBus, PortSide::Secondary, layer, OwnFrames::Discard, toPrimary);
    Forwarder forwarder(layer, mainPort, linePort, toPrimary, toSecondary);
} // namespace

BcuBase* setup()
{
    bcu.begin(MANUFACTURER, DEVICE_TYPE, APP_VERSION);
    layer.setOwnAddress(bcu.ownAddress());
    mainPort.begin();
    return &bcu;
}

void loop()
{
    forwarder.loop();
}

void loop_noapp()
{
    forwarder.loop();
}
