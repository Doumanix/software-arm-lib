/*
 * rp2350-coupler-link - build check of the forwarding core sbfwd and the TP port sbfwd_tp on the RP2350 with two
 * buses (SBLIB_BUS_COUNT 2).
 *
 * A BCU1 on bus 0 of the sblib is the main line of a line coupler (primary side); the line (secondary side) is bus 1 on
 * the pins of line B (RX GPIO1, TX GPIO0), a further bus of the sblib in PIO0 (sblib/extra_bus.h). The program links
 * the whole interrupt path of a coupler with two buses, so the RAM check after linking can follow it. Built, not run
 * on a device yet: the board with separate lines does not exist yet.
 * With SBLIB_BUS_COUNT 3 (preset rp2350-pico2-3-lines) a third bus on the pins of line C (RX GPIO3, TX GPIO2) in PIO1
 * begins as well and discards its frames: it shows that the alarms, state machines and DMA channels suffice for three
 * buses. A second coupler on it needs a second instance of the coupler, which is not part of this example.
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
#include "sblib/extra_bus.h"
#include "sblib/io_pin_names.h"
#include "sblib/ram_function.h"
#include "sblib/timer.h"

#include <hardware/pio.h>

#include <cstdint>

namespace
{
    constexpr int MANUFACTURER = 0x04;   //!< Jung, as rp2350-knx-bcu1
    constexpr int DEVICE_TYPE = 0x2060;  //!< as rp2350-knx-bcu1
    constexpr int APP_VERSION = 1;
    constexpr uint8_t QUEUE_PLACES = 8; //!< frames that wait for each port

    constexpr uint32_t LINE_B_RX = GPIO1; //!< RX of line B, bus 1
    constexpr uint32_t LINE_B_TX = GPIO0; //!< TX of line B, bus 1

    /** The layer status of the bus of a line: link and transport layer on. The bus interrupt calls it: RAM. */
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
    // Bus 1 in PIO0 next to bus 0: it runs the programs of bus 0
    ExtraBusTimer lineTimer(TIMER_BUS1, pio0, LINE_B_RX, LINE_B_TX);
    Bus lineBus(nullptr, lineTimer, LINE_B_RX, LINE_B_TX, CAP0, TIMER_MATCH_MAT0, &lineCallback);

#if SBLIB_BUS_COUNT > 2
    constexpr uint32_t LINE_C_RX = GPIO3; //!< RX of line C, bus 2
    constexpr uint32_t LINE_C_TX = GPIO2; //!< TX of line C, bus 2

    // Bus 2 in PIO1: PIO0 has no free state machine left
    ExtraBusTimer lineCTimer(TIMER_BUS2, pio1, LINE_C_RX, LINE_C_TX);
    Bus lineCBus(nullptr, lineCTimer, LINE_C_RX, LINE_C_TX, CAP0, TIMER_MATCH_MAT0, &lineCallback);
#endif

    GroupFilterTable filterTable;
    CouplerNetworkLayer layer(filterTable);
    QueuedFrame toPrimaryPlaces[QUEUE_PLACES];
    QueuedFrame toSecondaryPlaces[QUEUE_PLACES];
    FrameQueue toPrimary(toPrimaryPlaces);
    FrameQueue toSecondary(toSecondaryPlaces);
    TpPort mainPort(*bcu.bus, PortSide::Primary, layer, OwnFrames::ToUpperLayers, toSecondary);
    TpPort linePort(lineBus, PortSide::Secondary, layer, OwnFrames::Discard, toPrimary);
    Forwarder forwarder(layer, mainPort, linePort, toPrimary, toSecondary);

    void run()
    {
        forwarder.loop();
#if SBLIB_BUS_COUNT > 2
        if (lineCBus.telegramReceived())
        {
            lineCBus.discardReceivedTelegram();
        }
#endif
    }
} // namespace

// The bus interrupt of the further buses, in RAM like the one of bus 0 (sblib/extra_bus.h)
extern "C" SBLIB_RAM_FUNCTION void TIMER_BUS1_IRQHandler()
{
    lineBus.timerInterruptHandler();
}

#if SBLIB_BUS_COUNT > 2
extern "C" SBLIB_RAM_FUNCTION void TIMER_BUS2_IRQHandler()
{
    lineCBus.timerInterruptHandler();
}
#endif

BcuBase* setup()
{
    // Bus 0 first: the further buses run its programs
    bcu.begin(MANUFACTURER, DEVICE_TYPE, APP_VERSION);
    layer.setOwnAddress(bcu.ownAddress());
    lineBus.begin(bcu.ownAddress());
#if SBLIB_BUS_COUNT > 2
    lineCBus.begin(bcu.ownAddress());
#endif
    mainPort.begin();
    linePort.begin();
    return &bcu;
}

void loop()
{
    run();
}

void loop_noapp()
{
    run();
}
