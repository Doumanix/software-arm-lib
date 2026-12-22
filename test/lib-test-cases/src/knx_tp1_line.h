/**
 * Emulated KNX TP1 line for unit tests of Bus from the outside.
 *
 * The line drives the emulated registers of timer16_1 (_LPC_TMR16B1) and the RX pin of the bus under test over time:
 * the timer counter runs in microseconds, match and capture events raise the interrupt flags as configured in MCR
 * and CCR and call Bus::timerInterruptHandler(). A remote device sends characters as low pulses on the line; the
 * transmissions of the bus are read from its PWM output and decoded. The bus is only used through its public
 * interface.
 *
 * Character timing as in KNX 03_02_02 v01.03.03: 9600 bit/s, a 0 bit is a low pulse of 35 us at the start of its bit
 * time (1.1.2, Figure 6, p. 8); a character has a start bit, 8 data bits (least significant first), an even parity
 * bit and a stop bit (Figure 3, p. 6); the next character of a frame follows after two bit times, the acknowledge
 * character 15 bit times after the frame (1.4.1, p. 23).
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef SBLIB_TEST_LIB_TEST_CASES_KNX_TP1_LINE_H_
#define SBLIB_TEST_LIB_TEST_CASES_KNX_TP1_LINE_H_

#include <sblib/eib/bus.h>

#include <cstdint>
#include <vector>

/**
 * A character the bus under test sent on the line.
 */
struct LineCharacter
{
    uint64_t start;   //!< Time of the falling edge of the start bit in us
    uint8_t value;    //!< The data bits
    bool parityValid; //!< The parity bit makes the number of 1 bits even
};

class KnxTp1Line
{
public:
    static constexpr uint32_t TP1_BIT_TIME = 104;      //!< 9600 bit/s
    static constexpr uint32_t TP1_BIT_PULSE_TIME = 35; //!< Low pulse of a 0 bit

    // A character: start bit 0, data bits 1..8 (least significant first), parity bit 9, stop bit 10 (Figure 3, p. 6)
    static constexpr uint32_t DATA_BITS = 8;                                       //!< Data bits of a character
    static constexpr uint32_t FIRST_DATA_BIT_INDEX = 1;                            //!< Bit after the start bit
    static constexpr uint32_t PARITY_BIT_INDEX = FIRST_DATA_BIT_INDEX + DATA_BITS; //!< Bit after the data bits
    static constexpr uint32_t STOP_BIT_INDEX = PARITY_BIT_INDEX + 1;               //!< Bit after the parity bit
    static constexpr uint32_t CHARACTER_BITS = STOP_BIT_INDEX + 1;                 //!< Bits of a character

    // The next character of a frame starts two bit times after the stop bit (1.4.1, p. 23)
    /** Pause between characters */
    static constexpr uint32_t CHARACTER_GAP_BIT_TIMES = 2;
    /** Character and pause */
    static constexpr uint32_t CHARACTER_BIT_TIMES = CHARACTER_BITS + CHARACTER_GAP_BIT_TIMES;
    static constexpr uint32_t ACK_WAIT_BIT_TIMES = 15; //!< From the end of a frame to the acknowledge character
    static constexpr uint32_t IDLE_BIT_TIMES = 50;     //!< Idle line before a frame (2.3.1, p. 32)

    /**
     * @param bus - The bus under test, on timer16_1 with capture channel CAP0; Bus::begin() is not called yet
     */
    explicit KnxTp1Line(Bus& bus);

    /**
     * Let the time run and handle the timer events of the bus.
     *
     * @param microseconds - The time to run
     */
    void run(uint64_t microseconds);

    /**
     * Send characters from a remote device, starting after the given delay.
     *
     * @param octets - The characters
     * @param count  - The number of characters
     * @param delay  - Time from now to the start bit of the first character in us
     * @return The time of the end of the last stop bit in us
     */
    uint64_t send(const uint8_t* octets, uint16_t count, uint64_t delay);

    /**
     * Send a frame from a remote device after 50 bit times of idle line and run until the bus has acknowledged it
     * or the acknowledge time is over.
     *
     * @param octets - The frame including the check octet
     * @param count  - The number of octets
     */
    void sendFrameAndRun(const uint8_t* octets, uint16_t count);

    /** @return The current time in us */
    [[nodiscard]] uint64_t now() const;

    /** @return The characters the bus sent so far */
    [[nodiscard]] std::vector<LineCharacter> sentCharacters() const;

    /** Forget the characters the bus sent so far */
    void clearSentCharacters();

    /**
     * Run until the bus has sent the given number of characters, at most the given time.
     *
     * @param count       - The number of characters
     * @param maxDuration - The longest time to run in us
     * @return The characters sent so far
     */
    std::vector<LineCharacter> runUntilSent(size_t count, uint64_t maxDuration);

    /**
     * Answer the last character the bus sent with an acknowledge character of a remote device 15 bit times after
     * its end, and run until the bus has handled it.
     *
     * @param character - The acknowledge character, e.g. SB_BUS_ACK
     */
    void acknowledge(uint8_t character);

private:
    void advanceTime(uint64_t dt);
    void advance(uint64_t dt);
    void handleEdges(uint32_t& flags);
    [[nodiscard]] bool remoteLow(uint64_t time) const;
    [[nodiscard]] uint64_t nextEventIn() const;
    void callInterruptHandler(uint32_t flags);
    void markCounter();
    void checkRestart();

    Bus& bus;
    uint64_t time = 0;
    bool lineLow = false;
    bool output = false;
    uint32_t markedCounter = 0;
    std::vector<uint64_t> remotePulses;  //!< Start times of the low pulses of the remote device
    std::vector<uint64_t> ownPulses;     //!< Start times of the low pulses of the bus under test
};

#endif /* SBLIB_TEST_LIB_TEST_CASES_KNX_TP1_LINE_H_ */
