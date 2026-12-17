/**
 * The KNX TP1 line at the bus timer of the LPC111x, driven from outside: another device sends and answers, the model
 * runs the time of the timer and decodes what the bus of the lib sends
 *
 * The lib drives the bus with one timer (Bus in bus.cpp, on the LPC timer16_1 with CAP0 and MAT0, bcu_base.cpp). On
 * the host the timer is only a set of registers. The model plays the timer hardware around these registers:
 *  - the counter TC runs with 1 us per tick (prescaler TIMER_PRESCALER, bus_const.h) and wraps at the width of the
 *    timer; a write of TC, and the counter reset of restart() (TCR = 2, then 1), take effect at the current time.
 *    A plain register keeps no trace of the reset: the model leaves the unused bit 4 set in TCR (Marker) and sees a
 *    restart() as the bit cleared,
 *  - a match register i acts when TC reaches it: MCR bit 3i sets its interrupt flag in IR, bit 3i+1 resets TC one
 *    tick later; with PWMC bit 0 the match output MAT0 (PIN_EIB_TX) goes high at the match and low at the reset of TC
 *    (the lib's own emulation of this timer: sblib/src/rp2350/timer.cpp, file comment),
 *  - the TX pin high pulls the line low; a falling edge of the line loads CR0 with TC if CCR bit 1 is set and sets
 *    the capture flag in IR if CCR bit 2 is set. The RX pin (PIN_EIB_RX) reads the level of the line,
 *  - the interrupt is a call of busTimerInterrupt() (bus_irq_probe.h) with the flags of the event in IR, a capture
 *    @ref InterruptLatency after the edge, a match at once. The handler clears the flags by writes of IR; on the host
 *    such a write sets them, so the model writes IR before each call.
 *
 * Signals of the other device (KNX 03_02_02, values of the lib in bus_const.h): 9600 bit/s, one bit time 104 us
 * (BIT_TIME), a 0 bit is a pulse of 35 us (BIT_PULSE_TIME) at the start of its bit time, a 1 bit no pulse. A character
 * is a start bit 0, 8 data bits (LSB first), an even parity bit and a stop bit 1; the characters of a frame start
 * 13 bit times apart. The acknowledge character follows 15 bit times after the last character, a frame comes at the
 * earliest 50 bit times after the last activity on the line (KNX-Spec-Summary, 03_02_02 chapter 2.3).
 *
 * The decoder reads the bus's own pulses on the TX pin with the same rules: a pulse at least 10.5 bit times after the
 * start bit of the running character starts a new one. A frame ends with the character that completes its length
 * (length field of a standard frame, octet 5); a single character with bit 4 clear is an acknowledge.
 *
 * The system time runs with the model: each full millisecond of its time advances millis() (setMillis(), as in
 * i2c_line_model.cpp), so the foreground (e.g. BcuDefault::loop()) sees the time pass between two runs.
 *
 * Limits: one other device, no collision of two senders (a falling edge needs the line high before), no extended
 * frames in the decoder, no event of the timer during the InterruptLatency of a capture. Timer::stop() (TCR bit 0
 * cleared) and Timer::reset() (TCR bit 1 set and cleared again) are not modelled: the counter runs on and such a reset
 * leaves no trace; the bus uses only start() and restart().
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_CPU_EMU_BUS_LINE_MODEL_H_
#define SBLIB_TEST_CPU_EMU_BUS_LINE_MODEL_H_

#include <sblib/eib/bus.h>
#include "LPC11xx.h"

#include <cstdint>
#include <deque>
#include <vector>

/// The line at the bus timer with another device on it, see the file comment
class BusLineModel
{
public:
    using Bytes = std::vector<uint8_t>;

    /// One bit time of TP1 in microseconds (9600 bit/s)
    static constexpr uint32_t BitTime = 104;

    /// Duration of the pulse of a 0 bit in microseconds
    static constexpr uint32_t PulseTime = 35;

    /// Time from an edge to the call of the bus interrupt in microseconds (prolog of 3 to 5 us, bus.cpp)
    static constexpr uint32_t InterruptLatency = 5;

    /// Value of TCR between two steps: counter enabled (bit 0) and the unused bit 4, see the file comment
    static constexpr uint32_t Marker = 0x11;

    /// A frame the bus sent
    struct Frame
    {
        Bytes bytes;          //!< the characters of the frame
        uint64_t start = 0;   //!< time of its first falling edge in microseconds
        bool parityOk = true; //!< every character had an even parity and a stop bit
    };

    /**
     * The model of the line at @p bus, with the bus timer @p timer of @p width bits (timer16_1 in bcu_base.cpp).
     * Takes the registers as they are; the time starts at 0.
     */
    explicit BusLineModel(Bus& bus, LPC_TMR_TypeDef* timer = LPC_TMR16B1, uint32_t width = 16);

    /// Leaves TCR, IR and the RX pin as they were before the model, for the tests after it.
    ~BusLineModel();

    BusLineModel(const BusLineModel&) = delete;
    BusLineModel& operator=(const BusLineModel&) = delete;

    /// The other device sends @p frame, at the earliest 50 bit times after the last activity on the line.
    void transmit(const Bytes& frame);

    /**
     * The other device answers each data frame the bus sends from now on with the acknowledge character
     * @p character (e.g. SB_BUS_ACK, SB_BUS_NACK, SB_BUS_BUSY), 0 for no answer (default).
     */
    void answerWith(uint8_t character);

    /// Runs the time for @p microseconds.
    void run(uint64_t microseconds);

    /**
     * Runs the time until nothing is pending on the line and no interrupt of the timer can come, at most
     * @p limit microseconds. @return true if the line became quiet within the limit.
     */
    bool runUntilQuiet(uint64_t limit = 1000000);

    /// @return The frames the bus sent so far, acknowledges included.
    [[nodiscard]] const std::vector<Frame>& sent() const;

    /// Forgets the frames sent so far.
    void clearSent();

    /// @return The number of calls of the bus interrupt.
    [[nodiscard]] uint32_t interrupts() const;

    /// The frame @p frame with its check octet: the inverted XOR of all octets (KNX 03_02_02, odd parity per bit)
    [[nodiscard]] static Bytes withChecksum(Bytes frame);

private:
    /// A pulse of the other device on the line
    struct Pulse
    {
        uint64_t start;
        uint64_t end;
        bool started; //!< the line went low for it
    };

    /// What happens next on the line
    struct Event
    {
        uint64_t time = 0;        //!< 0: nothing can come
        uint32_t matchMask = 0;   //!< match channels that reach their value
        bool lineEdge = false;    //!< a pulse of the other device starts
        bool lineRelease = false; //!< a pulse of the other device ends
        bool decoderEnd = false;  //!< the running character of the bus ends
    };

    /// Runs the time up to @p end, or until the line is quiet if @p untilQuiet. @return true if it became quiet.
    bool runTo(uint64_t end, bool untilQuiet);
    /// Takes the writes of the lib to TC and TCR since the last step.
    void readWrites();
    /// Writes the counter at the current time to TC and the marker to TCR.
    void writeCounter();
    /// @return The counter at @p at.
    [[nodiscard]] uint32_t counterAt(uint64_t at) const;
    /// @return The ticks from @p counter until the counter reaches @p value.
    [[nodiscard]] uint64_t ticksUntil(uint32_t counter, uint32_t value) const;
    /// @return true if a match of @p channel starts a pulse on the TX pin.
    [[nodiscard]] bool pulseChannel(uint32_t channel) const;
    /// @return The next event, or one with time 0 if none can come.
    [[nodiscard]] Event nextEvent() const;
    /// Processes @p event.
    void step(const Event& event);
    /// Calls the bus interrupt at the current time with the flags @p flags.
    void interrupt(uint32_t flags);
    /// The line goes low at the current time. @return The capture flag if it comes with an interrupt, else 0.
    uint32_t lineFalls();
    /// The bus starts a pulse at the current time.
    void ownPulse();
    /// The running character of the bus ends.
    void endCharacter();
    /// Schedules the pulses of @p character from @p start on.
    void schedule(uint8_t character, uint64_t start);
    /// @return true if the line is low.
    [[nodiscard]] bool lineLow() const;
    /// Sets the RX pin to the level of the line.
    void updateRxPin() const;
    /// Advances millis() by the full milliseconds of the time since the last call.
    void advanceMillis();

    Bus& bus;
    LPC_TMR_TypeDef* timer;
    uint32_t mask;           //!< largest value of the counter
    uint64_t time = 0;       //!< current time in microseconds
    uint64_t anchorTime = 0; //!< the counter had @ref anchorCounter at this time
    uint32_t anchorCounter = 0;
    uint32_t written = 0;      //!< TC as the model left it
    bool txHigh = false;       //!< the match output MAT0 on the TX pin
    std::deque<Pulse> pulses;  //!< pulses of the other device, in order
    uint64_t lastActivity = 0; //!< end of the last pulse on the line
    uint8_t answer = 0;        //!< acknowledge of the other device, 0 for none
    uint32_t interruptCount = 0;
    uint64_t millisTime = 0; //!< the time of the last advance of millis(), on a full millisecond
    uint32_t savedTcr;       //!< TCR before the model
    uint32_t savedIr;        //!< IR before the model
    uint32_t savedRx;        //!< the RX pin word of MASKED_ACCESS before the model

    // Decoder of the pulses of the bus
    bool inCharacter = false;
    uint64_t characterStart = 0;
    uint32_t zeroBits = 0;  //!< bit k set: a pulse in bit k of the running character (0 = start bit)
    bool frameOpen = false; //!< a frame of the bus is being sent
    std::vector<Frame> frames;
};

#endif /* SBLIB_TEST_CPU_EMU_BUS_LINE_MODEL_H_ */
