/*
 *  bus.h - Low level EIB bus access.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_BUS_H_
#define SBLIB_KNX_BUS_H_

#ifdef SBLIB_BUS_MONITOR
#include <sblib/libconfig.h>
#include <sblib/platform_detect.h>

#ifndef SBLIB_PLATFORM_RP2350
#error "SBLIB_BUS_MONITOR needs the RP2350: the time of the start bit comes from its edge capture"
#endif
#ifdef BUSMONITOR
#error "SBLIB_BUS_MONITOR and the serial debug mode BUSMONITOR exclude each other"
#endif

#include <atomic>

#ifndef SBLIB_BUS_MONITOR_DEPTH
#define SBLIB_BUS_MONITOR_DEPTH 16
#endif
// The ring index is the free running count masked with the depth
static_assert(SBLIB_BUS_MONITOR_DEPTH >= 1 && SBLIB_BUS_MONITOR_DEPTH <= 256 &&
                      (SBLIB_BUS_MONITOR_DEPTH & (SBLIB_BUS_MONITOR_DEPTH - 1)) == 0,
              "SBLIB_BUS_MONITOR_DEPTH must be a power of 2 from 1 to 256");
#endif

#include <sblib/timer.h>
#include <sblib/eib/addr_tables.h>
#include <sblib/eib/bcu_const.h>
#include <sblib/eib/bus_const.h>
#include <sblib/eib/callback_bus.h>

#ifdef SBLIB_BUS_ACK_FILTER
#   include "sblib/eib/link_acknowledge.h"

#   ifndef SBLIB_BUS_RX_QUEUE_SIZE
#      define SBLIB_BUS_RX_QUEUE_SIZE 4
#   endif
constexpr uint8_t BUS_RX_QUEUE_SIZE_MIN = 2;  //!< A queue of one place is the single buffer without the option
constexpr uint8_t BUS_RX_QUEUE_SIZE_MAX = 64; //!< The places are counted with 8 bit, two place numbers add up
static_assert(SBLIB_BUS_RX_QUEUE_SIZE >= BUS_RX_QUEUE_SIZE_MIN && SBLIB_BUS_RX_QUEUE_SIZE <= BUS_RX_QUEUE_SIZE_MAX,
              "SBLIB_BUS_RX_QUEUE_SIZE must be a number from 2 to 64");
#endif

#ifdef SBLIB_BUS_EXTRA_ADDRESSES
// The index of a place is 8 bit wide
static_assert(SBLIB_BUS_EXTRA_ADDRESSES >= 1 && SBLIB_BUS_EXTRA_ADDRESSES <= 255,
              "SBLIB_BUS_EXTRA_ADDRESSES must be a number from 1 to 255");
#endif

/**
 * Low level class for EIB bus access.
 *
 * When creating a bus object, the handler for the timer must also be
 * created. Example:
 *
 * Bus myBus(timer32_0);
 * BUS_TIMER_INTERRUPT_HANDLER(TIMER32_0_IRQHandler, myBus);
 */
class Bus
{
public:
    /**
     * Create a bus access object.
     *
     * @param addrTable       - The address table of the associated bcu
     * @param aTimer          - The timer to use.
     * @param aRxPin          - The pin for receiving from the bus, e.g. PIO1_8
     * @param aTxPin          - The pin for sending to the bus, e.g. PIO1_10
     * @param aCaptureChannel - the timer capture channel of rxPin, e.g. CAP0
     * @param aPwmChannel     - the timer match channel of txPin, e.g. MAT0
     * @param aCallback       - Callback class to inform bcu of events, e.g. telegram sending finished
     */
    Bus(AddrTables* addrTable, Timer& aTimer, const uint32_t& aRxPin, const uint32_t& aTxPin,
        const TimerCapture& aCaptureChannel, const TimerMatch& aPwmChannel, CallbackBus* aCallback);

    /**
     * Begin using the bus.
     *
     * This powers on all used components.
     * This method must be called before the bus can be used.
     *
     * @param physicalAddress - The physical KNX address to use for bus communication.
     */
    void begin(uint16_t physicalAddress);

    /**
     * Waits for a safe time to pause bus access, then pauses bus access.
     *
     * @details A paused (@ref pause, @ref end) or stopped bus (before @ref begin, after @ref stopImmediately) returns
     *          at once, without the @pre; an enqueued telegram then waits for @ref resume, @ref begin discards it.
     * @pre Call from privileged Thread mode with interrupts enabled, no other priority mask
     *      blocking bus interrupts, and the bus timer running with its wake sources enabled.
     *      This method enables interrupts on return; it is not a nested critical section.
     * @param waitForTelegramSent - Whether to wait for an enqueued telegram to be sent or not.
     *                              When passing false, the enqueued telegram is sent out after resume().
     */
    void pause(bool waitForTelegramSent = false);

    /**
     * Resume bus access after it had been paused.
     *
     * @details Before @ref begin and after @ref stopImmediately without effect: the bus stays stopped until
     *          @ref begin.
     */
    void resume();

    /**
     * End using the bus.
     *
     * This powers the bus off.
     *
     * @details After @ref pause or @ref end, before @ref begin and after @ref stopImmediately returns at once.
     */
    void end();

    /**
     * @brief Stop the bus at once, e.g. on a bus voltage failure.
     *
     * @details Never waits and needs no interrupt, so it may interrupt a paused bus (@ref pause) or any state of the
     *          bus: disables the bus timer interrupt and clears its pending flags, stops a pulse on the TX pin and
     *          discards a telegram being received or sent. The bus stays stopped until @ref begin: @ref pause
     *          returns at once, @ref resume doesn't start it again.
     * @pre @ref begin was called. Callable from an interrupt handler of lower priority than the bus timer.
     */
    void stopImmediately();

    /**
     * The Bus processing loop. This is like the application's loop() function,
     * and is called automatically by main() when the BCU is activated with bcu.begin().
     */
    void loop();

    /**
     * @brief Interface to upper layer for sending a telegram.
     *
     * Is called from within the BCU-loop method. Is blocking if there is no free buffer pointer.
     *
     * The procedure is handling two buffer pointers: sendCurTel and SendNextTel, the received pointer is loaded to an available
     * free pointer or is waiting for a free pointer
     *
     * !!! As we have only one buffer at BCU level, the check for buffer free is needed on application before any buffer data is
     * written !!!
     *
     * A free buffer is indicated with "0" as the first byte in the buffer: buffer[0]=0
     *
     * Send a telegram. The checksum byte will be added at the end of telegram[].
     * Ensure that there is at least one byte space at the end of telegram[].
     *
     * @param telegram - the telegram to be sent.
     * @param length - the length of the telegram in sbSendTelegram[], without the checksum
     */
    void sendTelegram(uint8_t* telegram, uint16_t length);

#ifdef SBLIB_BUS_SEND_KEEP_SOURCE
    /**
     * @brief Send a telegram with the sender address that the caller wrote into it.
     *
     * @details Works as @ref sendTelegram (length check, checksum at telegram[length], queue, start, result of
     *          @ref sendStatus), but the sender address of the telegram is not replaced by the own address: standard
     *          frame octets 1 and 2, extended frame octets 2 and 3. The caller must write it. The library does
     *          not check it; every address is sent. The repetitions of the frame carry the same sender address.
     *          Nothing else in the library depends on the sender address of a frame that is sent.
     *
     * @param telegram - the telegram to be sent, with the sender address.
     * @param length - the length of the telegram in telegram[], without the checksum
     */
    void sendTelegramKeepSource(uint8_t* telegram, uint16_t length);
#endif

#if defined(SBLIB_BUS_ACK_FILTER) && defined(SBLIB_BUS_SEND_KEEP_SOURCE)
    /**
     * @brief Send a telegram with its sender address and repetitions of its own, for a port of a coupler.
     *
     * @details Works as @ref sendTelegramKeepSource, but the frame is repeated up to @p nackRetries times after a
     *          missing or negative acknowledge and up to @p busyRetries times after BUSY (nak_retry and busy_retry,
     *          KNX 03_02_02 v01.03.03 2.4.2, p. 40), instead of the numbers of @ref maxSendRetries and
     *          @ref maxSendBusyRetries. The numbers belong to this frame only: the bus takes them when the frame
     *          gets the place of the send queue and has the configured numbers again once the frame has ended or
     *          the bus is started again, so a frame of the own device always has them.
     *
     * @param telegram    - the telegram to be sent, with the sender address.
     * @param length      - the length of the telegram in telegram[], without the checksum
     * @param nackRetries - the repetitions after a missing or negative acknowledge, 0 for none
     * @param busyRetries - the repetitions after BUSY, 0 for none
     */
    void sendTelegramKeepSource(uint8_t* telegram, uint16_t length, uint8_t nackRetries, uint8_t busyRetries);
#endif

    /**
     * This method is called by the timer interrupt handler.
     * Consider it to be a private method and do not call it.
     */
    void timerInterruptHandler();

    /**
     * Test if there is a frame being sent (data frame or acknowledge frame).
     *
     * @return True if there is a frame to be sent, false if not.
     */
    [[nodiscard]] bool sendingFrame() const;

    /**
     * Test if there is a received telegram in @ref telegram.
     *
     * @details With SBLIB_BUS_ACK_FILTER a held frame does not count (see @ref holdReceivedTelegrams).
     * @return True if there is a telegram in @ref telegram, false if not.
     */
    [[nodiscard]] bool telegramReceived() const;

    /**
     * Discard the received telegram. Call this method when you successfully
     * processed the telegram.
     *
     * @details With SBLIB_BUS_ACK_FILTER the next frame of the receive queue, if any, moves into @ref telegram and
     *          @ref telegramLen. Interrupts are disabled for this short moment.
     */
    void discardReceivedTelegram();

    /**
     * Set the number of retries that we do send a telegram when it is not ACKed.
     *
     * @param retries - the number of retries. Default: 3.
     */
    void maxSendRetries(uint8_t retries);

    /**
     * Set the number of busy retries that we do send a telegram when we receive a BUSY from remote.
     *
     * @param retries - The number of retries.
     */
    void maxSendBusyRetries(uint8_t retries);

    void setOwnAddress(uint16_t newAddress);

    void setAddressTable(AddrTables* newAddressTable);

#ifdef SBLIB_BUS_SEND_RESULT
    /** How the last ended sending process of a data frame ended */
    enum class SendResult : uint8_t
    {
        None,            //!< No sending process has ended yet
        Acknowledged,    //!< The frame was sent and acknowledged (ACK)
        NotAcknowledged, //!< The frame was sent, but no ACK after all repetitions (NACK, BUSY or no acknowledge)
        NotSent,         //!< The frame never was sent completely: too many collisions
        Aborted,         //!< The frame was discarded by @ref stopImmediately or @ref begin
        Rejected         //!< The frame was not accepted by @ref sendTelegram (too long)
    };

    /** Mask of the count of the ended sending processes: the count runs modulo 2^24 (SEND_COUNT_Msk + 1) */
    static constexpr uint32_t SEND_COUNT_Msk = 0xffffffu;

    /** Result and number of the ended sending processes, read together by @ref sendStatus */
    struct SendStatus
    {
        uint32_t count;    //!< Number of ended sending processes, modulo 2^24 (SEND_COUNT_Msk), 0 before the first one
        SendResult result; //!< Result of the sending process that made @ref count
    };

    /**
     * @brief Result of the last ended sending process of a data frame.
     *
     * @details Every data frame given to @ref sendTelegram ends exactly once, and every ending counts once. Frames of
     *          the library itself (acknowledge frames) are not counted. The count and the result are read with one
     *          access, so they always belong together, also when an interrupt ends the next sending process meanwhile.
     *          Only reads, safe to call from the main program and from interrupts.
     *          To find the ending of an own frame: ask @ref sendingFrame (false) and read the count before
     *          @ref sendTelegram; the next count is the ending of that frame.
     *          Compare with (count - before) & @ref SEND_COUNT_Msk: 1 is the ending of that frame, more than 1
     *          means the result belongs to a later frame, the result of that frame is not known.
     * @return The count and the result
     */
    [[nodiscard]] SendStatus sendStatus() const;

    /**
     * @brief Test if the bus is at rest.
     *
     * @details True if the bus is not paused or stopped, no frame is queued or sent, nothing is received
     *          or waited for (acknowledge, repetition, wait time after a frame) and the bus was quiet for at least
     *          50 bit times (state IDLE). A received telegram in @ref telegram does not matter. Only reads.
     * @return True if the bus is at rest
     */
    [[nodiscard]] bool idle() const;
#endif

#ifdef SBLIB_BUS_EXTRA_ADDRESSES
    /**
     * @brief Set one of the additional physical addresses of the bus.
     *
     * @details A frame to a physical address that is set here is handled like a frame to the own address: it is
     *          taken, passed to the upper layer in @ref telegram and acknowledged (ACK, BUSY or NAK as for the own
     *          address). Group and broadcast frames are not affected. The own address and the sender address of
     *          frames to be sent are not affected either.
     *          The places are numbered from 0 to SBLIB_BUS_EXTRA_ADDRESSES - 1. A place holds 0 when it is free; a
     *          free place matches no address, also not the destination 0.0.0.
     *          Callable from the main program while the bus runs, without disabling interrupts: the address is
     *          one aligned 16-bit store and the bus interrupt reads each place once, so it sees the old or the new
     *          address, never a mix. A frame that is being received while the address changes may be handled with
     *          either one.
     *          The transport layer of the library (@ref TLayer4) knows only the own address; with
     *          it enabled, a frame to an additional address is acknowledged but not processed by it.
     *          The acknowledge is required by the specification: a KNXnet/IP server creates the layer 2
     *          acknowledges for the additionally accepted individual addresses, each tunnelling connection appears
     *          as a device of its own (KNX 03_08_04 Tunnelling 2.2.2).
     *
     * @param index   - The place, 0 to SBLIB_BUS_EXTRA_ADDRESSES - 1.
     * @param address - The physical address, 0 to free the place.
     * @return True if the place was set, false if the index is out of range (nothing is changed).
     */
    bool setExtraAddress(uint8_t index, uint16_t address);
#endif

#ifdef SBLIB_BUS_ACK_FILTER
    /**
     * @brief Filter that tells the acknowledge of a data frame that the bus does not take itself.
     *
     * @details Called in the bus interrupt at the end of the frame, before the acknowledge is sent 15 bit times after
     *          it (KNX 03_02_02 v01.03.03 2.2.7, p. 32). It must return within a few microseconds and must not
     *          block, wait or call the bus.
     * @param context - The pointer given to @ref setAckFilter.
     * @param frame   - The received octets, with the checksum.
     * @param length  - Number of octets in frame, at least 8.
     * @return The acknowledge of the frame.
     */
    using AckFilter = LinkAcknowledge (*)(void* context, const uint8_t* frame, uint16_t length);

    /**
     * @brief Set the filter that tells the acknowledge of a data frame that the bus does not take itself.
     *
     * @details The bus takes a frame to the own address, to an additional address, to a group address of the address
     *          table and the broadcast frame itself and acknowledges it as without filter. For any other data frame it
     *          asks the filter, which tells the acknowledge as a coupler that routes the frame does (KNX 03_03_03
     *          v02.01.01 2.4.2.4.4, p. 14; NOTE 1, p. 12):
     *          - None: no acknowledge, the frame is not taken,
     *          - Ack: the frame is taken like one to the own address and passed in @ref telegram. If there is no room
     *            for it in the receive queue, it gets no acknowledge, as a frame to the own address,
     *          - Nack, Busy: this acknowledge is sent, the frame is not taken.
     *          A frame to the own individual address is given to the filter as well, so that a coupler can protect
     *          itself (PHYS_IACK 3, KNX 03_05_01 v01.10.01 4.5.5, p. 93): Nack or Busy is sent and the frame is not
     *          taken, None and Ack leave it taken and acknowledged as without filter.
     *          A faulty frame (parity, stop bit, checksum) for which the filter tells an acknowledge gets a NACK, as
     *          a faulty frame to the own address (KNX 03_02_02 v01.03.03 2.4.2, p. 39). The rules of the link layer
     *          status (no acknowledge in bus monitor mode, none for poll frames) apply to all of them.
     *          Callable from the main program while the bus runs.
     *          With the option every frame that the bus takes goes into a receive queue of SBLIB_BUS_RX_QUEUE_SIZE
     *          places instead of the single buffer. @ref telegram and @ref telegramLen are its oldest frame;
     *          @ref discardReceivedTelegram moves the next one up. A frame that finds the queue full gets no
     *          acknowledge (KNX 03_02_02 v01.03.03 2.4.2, p. 39), the sender repeats it. The repetition of the frame
     *          taken last is acknowledged and not taken again, as with the single buffer.
     *          On the RP2350 the filter must run from RAM like the bus interrupt (SBLIB_RAM_FUNCTION).
     *
     * @param filter  - The filter, nullptr for none (default).
     * @param context - Passed to the filter on every call.
     */
    void setAckFilter(AckFilter filter, void* context);

    /**
     * @brief Hold every frame that the bus takes until @ref releaseReceivedTelegram, for a port of a coupler.
     * @details A port of a coupler looks at every received frame before the upper layers: it routes it and tells
     *          whether the own device gets it as well (KNX 03_03_03 v02.01.01 2.4.2.4.1 c, p. 13). With hold on, a
     *          frame that the bus takes waits in the receive queue: @ref telegramHeld is true for it, and
     *          @ref telegramReceived is false until @ref releaseReceivedTelegram, so the upper layers (e.g.
     *          @ref BcuBase::loop) don't see it. @ref discardReceivedTelegram drops it at once. Off by default.
     *          Switching hold on does not change the frames taken before. Switching it off releases every frame
     *          that is still held, so that the upper layers handle or discard it and none blocks the queue.
     * @param hold - True to hold the frames, false to pass them to the upper layers at once.
     */
    void holdReceivedTelegrams(bool hold);

    /**
     * @brief Test if the frame in @ref telegram waits for @ref releaseReceivedTelegram.
     * @return True if there is a frame and it is held, see @ref holdReceivedTelegrams.
     */
    [[nodiscard]] bool telegramHeld() const;

    /**
     * @brief Test if the bus took the frame in @ref telegram for the own device.
     * @details True for a frame to the own or an additional address, to a group address of the address table and
     *          for a broadcast frame: the frames that the bus takes itself. False for a frame that the bus took only
     *          on the ACK of the filter (see @ref setAckFilter).
     * @return True if the frame is one for the own device, false if there is no frame or it is not.
     */
    [[nodiscard]] bool telegramForOwnDevice() const;

    /**
     * @brief Pass the held frame in @ref telegram to the upper layers.
     * @details @ref telegramReceived becomes true for it; the upper layers discard it as usual. Without a held
     *          frame without effect.
     */
    void releaseReceivedTelegram();
#endif

#ifdef SBLIB_BUS_MONITOR
    /** A frame or acknowledge seen on the bus, as read by @ref monitorRead */
    struct MonitorFrame
    {
        uint32_t startUs;           //!< System time in us (time_us_32()) of the first falling edge of the frame
        uint8_t status;             //!< Bits MONITOR_*_Msk of bus_const.h, 0 if the frame is without error
        TelegramLength len;         //!< Number of octets in data, including the checksum
        uint8_t data[TelegramBufferSize]; //!< The octets as received, with the checksum
    };

    /**
     * @brief Switch the bus monitor on or off and empty its ring.
     *
     * @details With the monitor on, the frames that end on the bus are stored in a ring for @ref monitorRead: data
     *          frames (correct or not, to us or to anyone), the one-octet acknowledges (ACK, NAK, BUSY) and
     *          frames that are cut off. Off, the bus interrupt only reads the switch. Every call empties the ring and
     *          sets both counters to 0, also when the state does not change. Callable from the main program while
     *          the bus runs, without disabling interrupts (see the comment in bus.cpp).
     *          The monitor does not change the receive path (@ref telegram, @ref telegramReceived) and does not
     *          stop the acknowledges of the library: for a passive monitor the application clears
     *          BCU_STATUS_LINK_LAYER in the layer status of its CallbackBus.
     *          Not seen: frames and acknowledges that this device sends (it does not read them back), edges
     *          shorter than 3 us (filtered as spikes), a frame that is running when the monitor is switched on (it
     *          has no start time seen by the monitor; the next frame is stored), and a frame that the library breaks
     *          off: a collision of its own frame with an edge outside the bit grid ends in initState() and is neither
     *          stored nor counted. Only when a frame of this device collides with another one,
     *          the library goes on receiving it: the octets sent up to the collision and the rest of the frame
     *          that continues are stored as one frame that starts with the start bit of this device.
     *          The start time is that of the last edge seen before the interrupt ran: after an interrupt latency of
     *          more than about 100 us (e.g. flash writing) only the last edge counts, as for the capture of the bus.
     *          The main program and the bus interrupt must run on the same core (see the comment in bus.cpp).
     *          The status bits are listed in bus_const.h. A frame of more than TelegramBufferSize octets is stored
     *          with its first TelegramBufferSize octets, MONITOR_TRUNCATED_Msk and MONITOR_FRAME_ERROR_Msk.
     *
     * @param on - True to store the frames of the bus, false to store nothing.
     */
    void monitorMode(bool on);

    /**
     * @brief Take the oldest frame out of the monitor ring.
     *
     * @details Call from the main program (one reader). The ring holds SBLIB_BUS_MONITOR_DEPTH frames; the bus
     *          interrupt is the only writer. A frame that finds the ring full is dropped (the older ones stay) and
     *          counted by @ref monitorLost.
     *
     * @param frame - Receives the frame. Only frame.len octets of frame.data are written.
     * @return True if a frame was taken, false if the ring is empty (frame is not changed).
     */
    bool monitorRead(MonitorFrame& frame);

    /**
     * @brief Number of frames that were dropped because the ring was full, since the last @ref monitorMode.
     *
     * @return The count, 32 bit, wraps around.
     */
    [[nodiscard]] uint32_t monitorLost() const;

    /**
     * @brief Number of all frames seen since the last @ref monitorMode, the dropped ones included.
     *
     * @details The difference of two readings minus the difference of @ref monitorLost is the number of frames that
     *          were stored in between. Both counters are single 32 bit reads; two reads one after the other may
     *          differ by a frame that ended in between.
     * @return The count, 32 bit, wraps around.
     */
    [[nodiscard]] uint32_t monitorSeen() const;
#endif

#ifdef SBLIB_BUS_ACK_FILTER
    /**
     * The received telegram, the oldest place of the receive queue (see @ref setAckFilter).
     * The higher layer process should not change the telegram data in the buffer!
     */
    uint8_t* telegram = rxQueue[0];
#else
    /**
     * The received telegram.
     * The higher layer process should not change the telegram data in the buffer!
     */
    uint8_t* telegram = new uint8_t[TelegramBufferSize]{};
#endif

    /**
      * The total length of the received telegram in telegram[].
      */
#if SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH
    volatile uint16_t telegramLen = 0;
#else
    volatile uint8_t telegramLen = 0;
#endif

private:
    /**
     * Determines whether it is currently safe to pause bus access.
     *
     * @param waitForTelegramSent - Whether to wait for an enqueued telegram to be sent or not.
     */
    [[nodiscard]] bool canPause(bool waitForTelegramSent) const;

    /**
     * Switch to @ref Bus::INIT state
     * @details Re-sync to bus by ignoring all edges, until there was no edge for at least 50 bit times.
     */
    void initState();

    /**
     * Switch to @ref Bus::IDLE state
     * @details Set the Bus state machine to @ref Bus::IDLE state.
     *          We waited at least 50 Bit times (without cap event enabled),
     *          now we wait for next Telegram to receive.
     *          Configure the capture to falling edge and interrupt
     *          match register for low PWM output
     */
    void idleState();

    /**
     * Switch to @ref Bus::WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE state to trigger sending
     */
    void startSendingImmediately();

    /**
     * Initializes all class variables to prepare for the next transmission.
     */
    void prepareForSending();

    /**
     * Finish the telegram sending process.
     *
     * Notify upper layer of completion and prepare for next telegram transmission.
     */
    void finishSendingTelegram();

    /**
     * @brief Whether the repetitions of the kind of the last negative acknowledge are used up.
     *
     * @details KNX 03_02_02 v01.03.03 2.4.2 p. 40: after BUSY up to busy_retry repetitions, in all other cases up to
     *          nak_retry repetitions. The kind is @ref busy_wait_from_remote.
     * @return True if no further repetition of that kind is allowed.
     */
    [[nodiscard]] bool repeatLimitReached() const;

    /**
     * Track collision in sending process correctly.
     */
    void encounteredCollision();

    /**
     * Prepare the telegram for sending.
     *
     * @details Set the sender address to our own address, and calculate the checksum of the telegram.
     *          Stores the checksum in telegram[length].
     * @param telegram   The telegram to process
     * @param length     The length of the telegram
     */
    void prepareTelegram(uint8_t* telegram, uint16_t length) const;

    /**
     * Handle the received bytes on a low level. This function is called by
     * the function TIMER16_1_IRQHandler() to decide about further processing of the
     * received bytes.
     *
     * @param valid - 1 if all bytes had correct parity and the checksum is correct, 0 if not
     */
    void handleTelegram(bool valid);

    // These members are initialized in the constructor
    AddrTables* addressTable;    //!< Address table to check, if a telegram should be processed or not.
    Timer& timer;                //!< The timer
    uint32_t rxPin;              //!< The pin for bus receiving
    uint32_t txPin;              //!< The pin for bus sending
    TimerCapture captureChannel; //!< The timer channel that captures the timer value on the bus-in pin
    TimerMatch pwmChannel;       //!< The timer channel for PWM for sending
    TimerMatch timeChannel;      //!< The timer channel for timeouts
    CallbackBus* callBack;       //!< Callback instance to inform bcu of events, e.g. telegram sending finished
    uint16_t ownAddress;         //!< The physical KNX address to use for bus communication
#ifdef SBLIB_BUS_EXTRA_ADDRESSES
    /** The additional physical addresses that are acknowledged, 0 = free. Written by the main program, read by the
     *  bus interrupt. */
    volatile uint16_t extraAddresses[SBLIB_BUS_EXTRA_ADDRESSES] = {};
#endif
#ifdef SBLIB_BUS_ACK_FILTER
    /** The filter of @ref setAckFilter and its context. Written with interrupts disabled, read by the bus interrupt. */
    AckFilter ackFilter = nullptr;
    void* ackFilterContext = nullptr;

    /**
     * Store the frame in rx_telegram in the receive queue. Only called in the bus interrupt.
     * @param ownDevice - The bus takes the frame itself, not only on the ACK of the filter.
     * @return True if it was stored, false if the queue is full.
     */
    bool rxQueueStore(bool ownDevice);

    /**
     * The frame in @ref telegram is done: the next waiting frame moves into @ref telegram and @ref telegramLen,
     * telegramLen is 0 if none waits. Called in the bus interrupt or with interrupts disabled.
     */
    void rxQueueNext();

    /*
     * The receive queue: a ring of places. @ref telegram is the place rxQueueHead, it holds a frame if telegramLen is
     * not 0. The rxQueueWaiting frames behind it wait in the following places. Written by the bus interrupt and by
     * the main program with interrupts disabled.
     */
    uint8_t rxQueue[SBLIB_BUS_RX_QUEUE_SIZE][TelegramBufferSize] = {}; //!< The places
    TelegramLength rxQueueLength[SBLIB_BUS_RX_QUEUE_SIZE] = {};        //!< The length of the frame of each place
    uint8_t rxQueueHead = 0;    //!< Place of @ref telegram
    uint8_t rxQueueWaiting = 0; //!< Number of frames behind @ref telegram
    uint8_t rxQueueLast = 0;    //!< Place of the frame stored last, for the check of a repetition
    /*
     * The marks of each place, written by the bus interrupt before telegramLen shows the frame, so volatile: the main
     * program must not read them ahead of telegramLen.
     */
    volatile bool rxQueueOwnDevice[SBLIB_BUS_RX_QUEUE_SIZE] = {}; //!< The frame is one for the own device
    volatile bool rxQueueHeld[SBLIB_BUS_RX_QUEUE_SIZE] = {};      //!< The frame waits for its release
    volatile bool holdReceived = false; //!< See @ref holdReceivedTelegrams, read by the bus interrupt
#endif
    // End of members initialized in the constructor

    /** The states of the telegram sending/receiving state machine */
    enum State
    {
        INIT,                                        //!< The Lib is initializing, waiting for 50bit time inactivity on the bus
        IDLE,                                        //!< The lib is idle. there was no receiving or sending for at least 50bit times, only cap interrupt enabled, no timeout interrupt
        INIT_RX_FOR_RECEIVING_NEW_TEL,               //!< The Lib received a cap event, and we need to start/init receiving of a new Telegram
        RECV_WAIT_FOR_STARTBIT_OR_TELEND,            //!< The lib is waiting for Startbit (cap interrupt (low bit received) or timeout (end of stop bit: char end)) interrupt enabled
        RECV_BITS_OF_BYTE,                           //!< The lib is collecting all bit of a character
        RECV_WAIT_FOR_ACK_TX_START,                  //!< After Tel is received the lib is waiting for start sending an ACK to remote side.
        WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE, //!< Timeout event: Start sending the telegram (also triggered in sbSendTelegram[]), cap event: start RX of a new tel
        SEND_START_BIT,                              //!< Send a start bit
        SEND_BIT_0,                                  //!< Send the first bit of the current byte
        SEND_BITS_OF_BYTE,                           //!< Send the bits of the current byte
        SEND_END_OF_BYTE,                            //!< Middle of stop bit reached, decide what to do next
        SEND_END_OF_TX,                              //!< Finish sending current byte
        SEND_WAIT_FOR_RX_ACK_WINDOW,                 //!< after sending we wait for the ack receive window to start, only timeout event enabled
        SEND_WAIT_FOR_RX_ACK                         //!< after sending we wait for the ack in the ack receive window, cap event: rx start, timeout: repeat tel
    };

    State state = INIT;                              //!< The state of the lib's telegram sending/receiving
    uint8_t sendRetries = 0;                         //!< The number of repeats when sending a telegram
    uint8_t sendRetriesMax = NACK_RETRY_DEFAULT;     //!< The maximum number of repeats when sending a telegram.
    uint8_t sendBusyRetries = 0;                     //!< The number of busy repeats when sending a telegram
    uint8_t sendBusyRetriesMax = BUSY_RETRY_DEFAULT; //!< The maximum number of busy repeats when sending a telegram.
#ifdef SBLIB_BUS_ACK_FILTER
    // The numbers of maxSendRetries() and maxSendBusyRetries(); sendRetriesMax and sendBusyRetriesMax are those of the
    // frame being sent, which may have numbers of its own (sendTelegramKeepSource with repetitions)
    uint8_t configuredRetriesMax = NACK_RETRY_DEFAULT;
    uint8_t configuredBusyRetriesMax = BUSY_RETRY_DEFAULT;
    // The numbers for the next frame of sendTelegramKeepSource(), valid while frameRetriesPending is true
    uint8_t frameRetriesMax = 0;
    uint8_t frameBusyRetriesMax = 0;
    bool frameRetriesPending = false;

    /** The frame being sent has ended or is dropped: the next frame has the configured repetitions again */
    void restoreConfiguredRetries();
#endif
    uint8_t sendAck = 0;                             //!< Send an acknowledgment or not-acknowledge byte if != 0
    uint16_t nextByteIndex = 0;                      //!< The number of the next byte in the telegram
    uint16_t currentByte = 0;        //!< The current byte that is received/sent, including the parity bit
    uint16_t sendTelegramLen = 0;    //!< The size of the to be sent telegram in bytes (including the checksum).
    uint8_t* sendCurTelegram = nullptr; //!< The telegram that is currently being sent.
    uint8_t* rx_telegram = new uint8_t[TelegramBufferSize]{}; //!< Telegram buffer for the L1/L2 receiving process
    uint16_t bitMask = 0;            //!< Bit mask for the current byte
    uint32_t bitTime = 0;            //!< The bit-time within a byte when receiving
    bool parity = false;             //!< Parity bit of the current byte
    bool valid = false;              //!< True if parity is valid for all bits of the telegram
    uint8_t checksum = 0xff;         //!< Checksum of the telegram: 0 if valid at end of telegram

protected:
    uint16_t rx_error = RX_OK;       //!< hold the rx error flags of the rx process of the state machine

private:
    uint16_t tx_error = TX_OK;       //!< hold the tx error flags of the tx process of the state machine
    bool wait_for_ack_from_remote = false;  //!< sending process is requesting an ack from remote side
    bool busy_wait_from_remote = false;     //!< remote side is busy, re-send telegram after 150bit time wait
    bool repeatTelegram = false;            //!< need to repeat last telegram sent
    uint8_t collisions = 0;                 //!< Number of collisions when sending @ref sendCurTelegram
    /**
     * Why the bus timer has no source of its interrupt; a pause keeps a stop (@ref pause). Written with
     * interrupts disabled or before the bus timer interrupts (@ref begin), not read by the bus interrupt.
     */
    enum class Hold : uint8_t
    {
        None,    //!< Started (@ref begin, @ref resume)
        Paused,  //!< @ref pause, until @ref resume or @ref begin
        Stopped, //!< Before the first @ref begin, after @ref stopImmediately, until @ref begin
    };
    Hold hold = Hold::Stopped;
#ifdef SBLIB_BUS_SEND_RESULT
    /**
     * Count of the ended sending processes (bits 8..31) and their last result (bits 0..7), one word so a read is
     * atomic. Written only in the bus interrupt or with interrupts disabled.
     */
    volatile uint32_t sendStatusWord = 0;
    bool frameSentOnce = false; //!< The current frame was sent completely at least once

    /** Count one ended sending process with the given result */
    void recordSendResult(SendResult result);
#endif
#ifdef SBLIB_BUS_MONITOR
    /** Store the frame in rx_telegram in the monitor ring. Only called in the bus interrupt. */
    void monitorStore();

    volatile bool monitorOn = false;            //!< Frames are stored. Written by the main program.
    uint32_t monitorStartUs = 0;                //!< Time of the first falling edge of the frame being received
    volatile bool monitorStartValid = false;    //!< monitorStartUs belongs to the frame being received
    volatile uint32_t monitorSeenCount = 0;     //!< All frames seen. Written by the bus interrupt or the main program
    volatile uint32_t monitorLostCount = 0;     //!< Frames dropped. Written by the bus interrupt or the main program
    std::atomic<uint32_t> monitorHead{0};       //!< Frames stored, free running. Written by the bus interrupt
    std::atomic<uint32_t> monitorTail{0};       //!< Frames taken, free running. Written by the main program
    MonitorFrame monitorRing[SBLIB_BUS_MONITOR_DEPTH];
#endif
};


/**
 * Create an interrupt handler for the EIB bus access. This macro must be used
 * once for every Bus object that is created. For the default bus object, this is
 * done.
 *
 * @param handler - the name of the interrupt handler, e.g. TIMER16_0_IRQHandler
 * @param busObj - the bus object that shall receive the interrupt.
 */
#define BUS_TIMER_INTERRUPT_HANDLER(handler, busObj) \
    extern "C" void handler() { busObj.timerInterruptHandler(); }

#endif /* SBLIB_KNX_BUS_H_ */
