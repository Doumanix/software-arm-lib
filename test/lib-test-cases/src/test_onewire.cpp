/**
 * Unit tests of OneWire (sblib/src/onewire.cpp) with a model of the 1-Wire line at the pin
 *
 * The driver works on one pin: pinMode() switches between driving the line (OUTPUT) and releasing it (INPUT with
 * pull-up), digitalWrite() sets the driven level, digitalRead() samples the line and delayMicroseconds() spaces the
 * edges. On the host the GPIO registers only store values, and delayMicroseconds() runs the wait hooks
 * (cpu-emu/wait_hook.h) without a duration. The model runs in these waits: it notes what the driver does with the pin
 * during the wait (drives it low, drives it high, released) and puts the level of the line into the data register of
 * the pin, where the next digitalRead() finds it.
 *
 * The devices on the line answer in slots: a wait with the line released right after a wait with the line driven low
 * is the sample point of a slot (presence pulse after the reset pulse, read slot). A device that answers 0 holds the
 * line low in this wait and releases it in the next one.
 *
 * Limit of the host: the waits have no duration, so a write slot of a 1 and one of a 0 look the same (low, then high;
 * only the times differ, onewire.cpp:135-150). The tests see the kind and the order of the waits and the levels, not
 * the bits the driver writes. For the search with several devices each search therefore names the device it is
 * expected to end at, in the order of the search algorithm: at a new discrepancy the 0 branch first, at the last
 * discrepancy of the search before the 1 branch, at an earlier discrepancy the branch of the search before. The
 * devices that differ from it drop out. If the driver chose another direction, it would read the remaining bits of
 * another device and return a ROM that is none of them.
 *
 * The expected waits and the limit of the reset are the ones of the driver today (onewire.cpp, file and line at the
 * constants); the tests hold the current behaviour of the LPC11xx driver.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/digital_pin.h>
#include <sblib/onewire.h>
#include <sblib/platform.h>

#include <wait_hook.h>

#include <algorithm>
#include <array>
#include <deque>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    /// Pin of the line in these tests, a GPIO pin of port 0 without other use in the tests
    constexpr uint32_t LINE_PIN = PIO0_7;

    /// Upper bound of the waits the model serves since the last clearTrace(), far more than one search needs; after
    /// it the line is released and no device answers any more
    constexpr size_t MAX_WAITS = 1000;

    /// OneWireReset() waits for the line to come high: retries starts at 125 and is decremented before each wait,
    /// at 0 the reset gives up (onewire.cpp:85, 94-103)
    constexpr size_t RESET_RETRIES = 125;
    constexpr size_t RESET_HIGH_WAIT_LIMIT = RESET_RETRIES - 1;

    constexpr uint32_t BITS_PER_BYTE = 8;
    /// The ROM of a device has 8 bytes (OneWireSelect(const uint8_t rom[8]), onewire.h)
    constexpr uint32_t ROM_BYTES = 8;
    constexpr uint32_t ROM_BITS = ROM_BYTES * BITS_PER_BYTE;

    /// What the driver does with the pin during one wait
    enum class Drive : uint8_t
    {
        Released,
        Low,
        High,
    };

    using Trace = std::vector<Drive>;
    using Rom = std::array<uint8_t, ROM_BYTES>;

    /// Waits of OneWireReset() with the line high from the start: wait for high, reset pulse, presence sample, rest
    /// of the slot (onewire.cpp:94-117)
    const Trace RESET_WAITS{Drive::Released, Drive::Low, Drive::Released, Drive::Released};
    /// Waits of OneWireWriteBit() for a 1 and for a 0: low, then high (onewire.cpp:135-150)
    const Trace WRITE_SLOT{Drive::Low, Drive::High};
    /// Waits of OneWireReadBit(): low, sample, rest of the slot (onewire.cpp:169-178)
    const Trace READ_SLOT{Drive::Low, Drive::Released, Drive::Released};

    Trace repeat(const Trace& waits, const size_t times)
    {
        Trace result;
        for (size_t i = 0; i < times; i++)
        {
            result.insert(result.end(), waits.begin(), waits.end());
        }
        return result;
    }

    Trace concat(std::initializer_list<Trace> parts)
    {
        Trace result;
        for (const Trace& part: parts)
        {
            result.insert(result.end(), part.begin(), part.end());
        }
        return result;
    }

    /// The bits of @p value as the devices send them on the line, least significant bit first
    std::vector<bool> lsbFirst(const uint8_t value)
    {
        std::vector<bool> bits;
        for (uint32_t bit = 0; bit < BITS_PER_BYTE; bit++)
        {
            bits.push_back(((value >> bit) & 1) != 0);
        }
        return bits;
    }

    /// Bit @p bit of @p rom in the order of the search: byte 0 first, least significant bit first
    bool romBit(const Rom& rom, const uint32_t bit)
    {
        return ((rom[bit / BITS_PER_BYTE] >> (bit % BITS_PER_BYTE)) & 1) != 0;
    }

    /**
     * @brief The answers of the devices with @p roms to one search that ends at @p target: the presence pulse, then
     *        for each ROM bit the bit and its complement as the remaining devices pull the line low together.
     *
     * After each bit the devices whose bit differs from the bit of @p target drop out (see the file comment).
     */
    std::vector<bool> searchAnswers(const std::vector<Rom>& roms, const Rom& target)
    {
        std::vector<bool> answers{false}; // presence pulse
        std::vector<Rom> remaining = roms;
        for (uint32_t bit = 0; bit < ROM_BITS; bit++)
        {
            bool idBit = true;
            bool complement = true;
            for (const Rom& rom: remaining)
            {
                idBit = idBit && romBit(rom, bit);
                complement = complement && !romBit(rom, bit);
            }
            answers.push_back(idBit);
            answers.push_back(complement);

            const bool direction = romBit(target, bit);
            remaining.erase(std::remove_if(remaining.begin(), remaining.end(),
                                           [bit, direction](const Rom& rom) { return romBit(rom, bit) != direction; }),
                            remaining.end());
        }
        return answers;
    }

    /// The waits of one complete search: reset, command byte, then per ROM bit two read slots and one write slot
    Trace searchWaits()
    {
        return concat({RESET_WAITS, repeat(WRITE_SLOT, BITS_PER_BYTE),
                       repeat(concat({READ_SLOT, READ_SLOT, WRITE_SLOT}), ROM_BITS)});
    }

    /**
     * @brief The 1-Wire line at LINE_PIN with the devices on it, see the file comment.
     *
     * Installed for the lifetime of the object; it releases the pin when created and when destroyed.
     */
    class OneWireLineModel
    {
    public:
        /**
         * @param lowWaits Number of waits from the start in which a device holds the line low; 0 for a line that
         *                 is high from the start, MAX_WAITS for a line that stays low.
         */
        explicit OneWireLineModel(const size_t lowWaits = 0) :
            lowWaits(lowWaits),
            hook([this](bool) { return step(); })
        {
            releasePin();
            setLine(lowWaits == 0);
        }

        ~OneWireLineModel()
        {
            releasePin();
            setLine(false);
        }

        OneWireLineModel(const OneWireLineModel&) = delete;
        OneWireLineModel& operator=(const OneWireLineModel&) = delete;

        /// The devices answer the next slots with @p bits, in this order (false: the line is held low)
        void answer(const std::vector<bool>& bits) { answers.insert(answers.end(), bits.begin(), bits.end()); }

        /// @return What the driver did with the pin in each wait since the last clearTrace().
        [[nodiscard]] const Trace& trace() const { return waits; }

        void clearTrace() { waits.clear(); }

        /// @return The number of answers no slot has taken yet.
        [[nodiscard]] size_t pendingAnswers() const { return answers.size(); }

        /// @return true if the driver waited MAX_WAITS times since the last clearTrace().
        [[nodiscard]] bool limitReached() const { return waits.size() >= MAX_WAITS; }

        /// @return true if the driver drives the pin (output).
        [[nodiscard]] static bool driven() { return (port()->DIR & mask()) != 0; }

        /// @return true if the interrupt of the pin is enabled (GPIOnIE, UM10398 Table 179).
        [[nodiscard]] static bool interruptEnabled() { return (port()->IE & mask()) != 0; }

        /// @return true if the interrupt of the pin was enabled in a wait since the model was created.
        [[nodiscard]] bool interruptEnabledInWait() const { return interruptInWait; }

        /// @return The level digitalRead() sees.
        [[nodiscard]] static bool level() { return digitalRead(LINE_PIN); }

    private:
        size_t lowWaits;
        size_t waitCount = 0; //!< all waits since the model was created
        bool interruptInWait = false;
        Drive previous = Drive::Released;
        std::deque<bool> answers;
        Trace waits;
        WaitHook hook; //!< last member: installed when the state above is ready

        static LPC_GPIO_TypeDef* port() { return LPC_GPIO0; }

        static uint32_t mask() { return digitalPinToBitMask(LINE_PIN); }

        static void releasePin()
        {
            port()->DIR &= ~mask();
            port()->IE &= ~mask();
        }

        static void setLine(const bool high)
        {
            uint32_t value = 0;
            if (high)
            {
                value = mask();
            }
            port()->MASKED_ACCESS[mask()] = value;
        }

        static Drive currentDrive()
        {
            if (!driven())
            {
                return Drive::Released;
            }
            if ((port()->MASKED_ACCESS[mask()] & mask()) != 0)
            {
                return Drive::High;
            }
            return Drive::Low;
        }

        /// A device answers at the sample point of a slot: the first wait with the line released after it was low
        bool takeAnswer(const Drive drive)
        {
            const bool samplePoint = (drive == Drive::Released) && (previous == Drive::Low);
            if (!samplePoint || answers.empty() || limitReached())
            {
                return false;
            }
            const bool bit = answers.front();
            answers.pop_front();
            return !bit;
        }

        bool step()
        {
            const Drive drive = currentDrive();
            const bool holding = takeAnswer(drive); // a device holds the line low in this wait
            const bool heldFromStart = (waitCount < lowWaits) && !limitReached();
            if (drive == Drive::Released)
            {
                setLine(!holding && !heldFromStart);
            }
            waits.push_back(drive);
            interruptInWait = interruptInWait || interruptEnabled();
            previous = drive;
            waitCount++;
            return false;
        }
    };

    // Two DS18B20 like ROMs (family code 0x28); they differ first in bit 1 of byte 1 (0x11 and 0x13)
    constexpr Rom ROM_A{0x28, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
    constexpr Rom ROM_B{0x28, 0x13, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
    // A third ROM that differs from ROM_A only in bit 0 of byte 2 (0x22 and 0x23): with ROM_A and ROM_B a second
    // discrepancy after the first one
    constexpr Rom ROM_C{0x28, 0x11, 0x23, 0x33, 0x44, 0x55, 0x66, 0x77};
    // A ROM with family code 0 (byte 0), which the search does not accept as a device
    constexpr Rom ROM_FAMILY_0{0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
} // namespace

TEST_CASE("OneWire reset: presence pulse", "[onewire]")
{
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);
    line.answer({false});

    REQUIRE(wire.OneWireReset());
    REQUIRE(line.trace() == RESET_WAITS);
    REQUIRE(line.pendingAnswers() == 0);
    REQUIRE_FALSE(OneWireLineModel::driven());
}

TEST_CASE("OneWire reset: no device answers", "[onewire]")
{
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);

    REQUIRE_FALSE(wire.OneWireReset());
    REQUIRE(line.trace() == RESET_WAITS);
    REQUIRE_FALSE(OneWireLineModel::driven());
}

TEST_CASE("OneWire reset: line low at the start, then high", "[onewire]")
{
    // The line comes high after three waits; the reset then waits once more before the pulse (onewire.cpp:103-106)
    constexpr size_t LOW_WAITS = 3;
    constexpr size_t EXTRA_WAIT = 1;
    OneWireLineModel line(LOW_WAITS);
    OneWire wire;
    wire.OneWireInit(LINE_PIN);
    line.answer({false});

    REQUIRE(wire.OneWireReset());
    const Trace expected = concat({repeat({Drive::Released}, LOW_WAITS + EXTRA_WAIT), RESET_WAITS});
    REQUIRE(line.trace() == expected);
}

TEST_CASE("OneWire reset: line held low gives up at the limit", "[onewire]")
{
    OneWireLineModel line(MAX_WAITS);
    OneWire wire;
    wire.OneWireInit(LINE_PIN);
    line.answer({false});

    REQUIRE_FALSE(wire.OneWireReset());
    REQUIRE(line.trace() == repeat({Drive::Released}, RESET_HIGH_WAIT_LIMIT));
    REQUIRE_FALSE(line.limitReached());
    REQUIRE(line.pendingAnswers() == 1); // no reset pulse, so no slot
    REQUIRE_FALSE(OneWireLineModel::driven());
}

TEST_CASE("OneWire: pin interrupt off in the waits, afterwards as before the call", "[onewire]")
{
    // A call of the driver with the line it runs on and the answers of the devices
    struct InterruptCase
    {
        const char* name;
        size_t lowWaits;
        std::vector<bool> answers;
        void (*call)(const OneWire&);
    };
    constexpr uint8_t BYTE = 0xCC;
    const std::vector<InterruptCase> cases{
            {"reset", 0, {false}, [](const OneWire& wire) { wire.OneWireReset(); }},
            {"reset, line held low", MAX_WAITS, {}, [](const OneWire& wire) { wire.OneWireReset(); }},
            {"write bit", 0, {}, [](const OneWire& wire) { wire.OneWireWriteBit(1); }},
            {"write byte", 0, {}, [](const OneWire& wire) { wire.OneWireWrite(BYTE); }},
            {"write bytes", 0, {},
             [](const OneWire& wire)
             {
                 const uint8_t bytes[] = {BYTE, BYTE};
                 wire.OneWireWriteBytes(bytes, static_cast<uint16_t>(sizeof(bytes)));
             }},
            {"read bit", 0, {true}, [](const OneWire& wire) { wire.OneWireReadBit(); }},
            {"read byte", 0, lsbFirst(BYTE), [](const OneWire& wire) { wire.OneWireRead(); }},
            {"power off", 0, {}, [](const OneWire& wire) { wire.OneWireDePower(); }},
    };
    const bool enabledBefore = GENERATE(false, true);
    const InterruptCase& interruptCase = GENERATE_REF(from_range(cases));
    CAPTURE(interruptCase.name, enabledBefore);
    OneWireLineModel line(interruptCase.lowWaits);
    OneWire wire;
    wire.OneWireInit(LINE_PIN);
    line.answer(interruptCase.answers);
    if (enabledBefore)
    {
        pinEnableInterrupt(LINE_PIN);
    }

    interruptCase.call(wire);

    REQUIRE_FALSE(line.interruptEnabledInWait());
    REQUIRE(OneWireLineModel::interruptEnabled() == enabledBefore);
}

TEST_CASE("OneWire write bit: write slot, line driven high afterwards", "[onewire]")
{
    const uint8_t value = GENERATE(0, 1);
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);

    wire.OneWireWriteBit(value);
    REQUIRE(line.trace() == WRITE_SLOT);
    REQUIRE(OneWireLineModel::driven());
    REQUIRE(OneWireLineModel::level());
}

TEST_CASE("OneWire read bit: sample of the line in the slot", "[onewire]")
{
    const bool sent = GENERATE(false, true);
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);
    line.answer({sent});

    REQUIRE(wire.OneWireReadBit() == static_cast<uint8_t>(sent));
    REQUIRE(line.trace() == READ_SLOT);
    REQUIRE(line.pendingAnswers() == 0);
    REQUIRE_FALSE(OneWireLineModel::driven());
}

TEST_CASE("OneWire read byte: least significant bit first", "[onewire]")
{
    // 0x2C read with the most significant bit first would be 0x34
    constexpr uint8_t SENT = 0x2C;
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);
    line.answer(lsbFirst(SENT));

    REQUIRE(wire.OneWireRead() == SENT);
    REQUIRE(line.trace() == repeat(READ_SLOT, BITS_PER_BYTE));
    REQUIRE(line.pendingAnswers() == 0);
}

TEST_CASE("OneWire read bytes: one byte after the other", "[onewire]")
{
    const std::vector<uint8_t> sent{0x2C, 0x81};
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);
    for (const uint8_t value: sent)
    {
        line.answer(lsbFirst(value));
    }

    std::vector<uint8_t> received(sent.size());
    wire.OneWireReadBytes(received.data(), static_cast<uint16_t>(received.size()));
    REQUIRE(received == sent);
    REQUIRE(line.trace() == repeat(READ_SLOT, sent.size() * BITS_PER_BYTE));
}

TEST_CASE("OneWire write byte: eight write slots, then the line released", "[onewire]")
{
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);

    wire.OneWireWrite(0xCC);
    REQUIRE(line.trace() == repeat(WRITE_SLOT, BITS_PER_BYTE));
    REQUIRE_FALSE(OneWireLineModel::driven());
}

TEST_CASE("OneWire write byte in parasite power mode: line stays driven high", "[onewire]")
{
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN, true);

    wire.OneWireWrite(0xCC);
    REQUIRE(line.trace() == repeat(WRITE_SLOT, BITS_PER_BYTE));
    REQUIRE(OneWireLineModel::driven());
    REQUIRE(OneWireLineModel::level());
}

TEST_CASE("OneWire write bytes: write slots of all bytes, then the line released", "[onewire]")
{
    const std::vector<uint8_t> data{0x4E, 0x00};
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);

    wire.OneWireWriteBytes(data.data(), static_cast<uint16_t>(data.size()));
    REQUIRE(line.trace() == repeat(WRITE_SLOT, data.size() * BITS_PER_BYTE));
    REQUIRE_FALSE(OneWireLineModel::driven());
}

TEST_CASE("OneWire select and skip: command and ROM as write slots", "[onewire]")
{
    constexpr size_t COMMAND_BYTES = 1;
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);

    wire.OneWireSelect(ROM_A.data());
    REQUIRE(line.trace() == repeat(WRITE_SLOT, (COMMAND_BYTES + ROM_BYTES) * BITS_PER_BYTE));
    REQUIRE_FALSE(OneWireLineModel::driven());

    line.clearTrace();
    wire.OneWireSkip();
    REQUIRE(line.trace() == repeat(WRITE_SLOT, COMMAND_BYTES * BITS_PER_BYTE));
    REQUIRE_FALSE(OneWireLineModel::driven());
}

TEST_CASE("OneWire search: one device, then the end of the search", "[onewire]")
{
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);
    line.answer(searchAnswers({ROM_A}, ROM_A));

    Rom found{};
    REQUIRE(wire.OneWireSearch(found.data()));
    REQUIRE(found == ROM_A);
    REQUIRE(line.trace() == searchWaits());
    REQUIRE(line.pendingAnswers() == 0);

    line.clearTrace();
    Rom untouched{};
    REQUIRE_FALSE(wire.OneWireSearch(untouched.data()));
    REQUIRE(line.trace().empty());
    REQUIRE(untouched == Rom{});
}

TEST_CASE("OneWire search: two devices, then the end of the search", "[onewire]")
{
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);
    const std::vector<Rom> roms{ROM_B, ROM_A};

    line.answer(searchAnswers(roms, ROM_A));
    Rom first{};
    REQUIRE(wire.OneWireSearch(first.data()));
    REQUIRE(first == ROM_A);
    REQUIRE(line.pendingAnswers() == 0);

    line.clearTrace();
    line.answer(searchAnswers(roms, ROM_B));
    Rom second{};
    REQUIRE(wire.OneWireSearch(second.data()));
    REQUIRE(second == ROM_B);
    REQUIRE(line.trace() == searchWaits());
    REQUIRE(line.pendingAnswers() == 0);

    line.clearTrace();
    Rom untouched{};
    REQUIRE_FALSE(wire.OneWireSearch(untouched.data()));
    REQUIRE(line.trace().empty());
    REQUIRE(untouched == Rom{});
}

TEST_CASE("OneWire search: three devices with two discrepancies, then the end of the search", "[onewire]")
{
    // First search: 0 at bit 1 of byte 1 and at bit 0 of byte 2 (ROM_A). Second search: the same branch as before at
    // the earlier discrepancy, 1 at the last one (ROM_C). Third search: 1 at the remaining discrepancy (ROM_B).
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);
    const std::vector<Rom> roms{ROM_B, ROM_C, ROM_A};

    for (const Rom& expected: {ROM_A, ROM_C, ROM_B})
    {
        CAPTURE(expected);
        line.clearTrace();
        line.answer(searchAnswers(roms, expected));
        Rom found{};
        REQUIRE(wire.OneWireSearch(found.data()));
        REQUIRE(found == expected);
        REQUIRE(line.trace() == searchWaits());
        REQUIRE(line.pendingAnswers() == 0);
    }

    line.clearTrace();
    Rom untouched{};
    REQUIRE_FALSE(wire.OneWireSearch(untouched.data()));
    REQUIRE(line.trace().empty());
    REQUIRE(untouched == Rom{});
}

TEST_CASE("OneWire search: family code 0 is no success and starts the search over", "[onewire]")
{
    // The second search runs over the line again like a first one (reset, command, all ROM bits)
    constexpr uint32_t SEARCHES = 2;
    OneWireLineModel line;
    OneWire wire;
    wire.OneWireInit(LINE_PIN);

    for (uint32_t search = 0; search < SEARCHES; search++)
    {
        CAPTURE(search);
        line.clearTrace();
        line.answer(searchAnswers({ROM_FAMILY_0}, ROM_FAMILY_0));
        Rom untouched = ROM_A;
        REQUIRE_FALSE(wire.OneWireSearch(untouched.data()));
        REQUIRE(untouched == ROM_A);
        REQUIRE(line.trace() == searchWaits());
        REQUIRE(line.pendingAnswers() == 0);
    }
}

namespace
{
    /// Polynomial of the 1-Wire CRC8, x^8 + x^5 + x^4 + 1, in normal form (most significant term left out)
    constexpr uint32_t CRC8_POLYNOMIAL = 0x31;
    constexpr uint32_t CRC8_WIDTH = 8;
    /// Polynomial of the 1-Wire CRC16, x^16 + x^15 + x^2 + 1, in normal form
    constexpr uint32_t CRC16_POLYNOMIAL = 0x8005;
    constexpr uint32_t CRC16_WIDTH = 16;

    uint32_t reflect(const uint32_t value, const uint32_t width)
    {
        uint32_t result = 0;
        for (uint32_t bit = 0; bit < width; bit++)
        {
            result |= ((value >> bit) & 1) << (width - 1 - bit);
        }
        return result;
    }

    /**
     * @brief Reference CRC, independent of the driver: polynomial division bit by bit with the register in normal
     *        form (most significant bit first), the input bits and the result reflected as the 1-Wire CRCs use them
     *        (least significant bit first), no final inversion.
     */
    uint32_t referenceCrc(const std::vector<uint8_t>& data, const uint32_t polynomial, const uint32_t width,
                          const uint32_t start = 0)
    {
        const uint32_t widthMask = (uint32_t{1} << width) - 1;
        uint32_t remainder = reflect(start, width);
        for (const uint8_t value: data)
        {
            for (uint32_t bit = 0; bit < BITS_PER_BYTE; bit++)
            {
                const uint32_t inputBit = (value >> bit) & 1;
                const uint32_t topBit = (remainder >> (width - 1)) & 1;
                remainder = (remainder << 1) & widthMask;
                if ((topBit ^ inputBit) != 0)
                {
                    remainder ^= polynomial;
                }
            }
        }
        return reflect(remainder, width);
    }

    const std::vector<std::vector<uint8_t>> CRC_DATA{
            {},
            {0x00},
            {0xFF},
            {0x28, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66},
            {0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39},
            {0x0F, 0xAA, 0x00, 0x55, 0xF0, 0x01, 0x80, 0xC3, 0x3C, 0x7E, 0xE7},
    };
} // namespace

TEST_CASE("OneWire CRC8 against a bitwise reference", "[onewire]")
{
    for (const std::vector<uint8_t>& data: CRC_DATA)
    {
        CAPTURE(data);
        const uint32_t expected = referenceCrc(data, CRC8_POLYNOMIAL, CRC8_WIDTH);
        REQUIRE(OneWire::OneWireCRC8(data.data(), static_cast<uint8_t>(data.size())) == expected);
    }
}

TEST_CASE("OneWire CRC8 over a ROM with its CRC byte is 0", "[onewire]")
{
    std::vector<uint8_t> rom{0x28, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    rom.push_back(static_cast<uint8_t>(referenceCrc(rom, CRC8_POLYNOMIAL, CRC8_WIDTH)));

    REQUIRE(OneWire::OneWireCRC8(rom.data(), static_cast<uint8_t>(rom.size())) == 0);
}

TEST_CASE("OneWire CRC16 against a bitwise reference", "[onewire]")
{
    for (const std::vector<uint8_t>& data: CRC_DATA)
    {
        CAPTURE(data);
        const uint32_t expected = referenceCrc(data, CRC16_POLYNOMIAL, CRC16_WIDTH);
        REQUIRE(OneWire::OneWireCRC16(data.data(), static_cast<uint16_t>(data.size())) == expected);
    }
}

TEST_CASE("OneWire CRC16 with a start value continues a CRC", "[onewire]")
{
    const std::vector<uint8_t> head{0x0F, 0xAA, 0x00};
    const std::vector<uint8_t> tail{0x55, 0xF0, 0x01};
    std::vector<uint8_t> whole = head;
    whole.insert(whole.end(), tail.begin(), tail.end());
    const auto start = static_cast<uint16_t>(referenceCrc(head, CRC16_POLYNOMIAL, CRC16_WIDTH));

    const uint32_t expected = referenceCrc(whole, CRC16_POLYNOMIAL, CRC16_WIDTH);
    REQUIRE(referenceCrc(tail, CRC16_POLYNOMIAL, CRC16_WIDTH, start) == expected);
    REQUIRE(OneWire::OneWireCRC16(tail.data(), static_cast<uint16_t>(tail.size()), start) == expected);
}

TEST_CASE("OneWire check CRC16: inverted CRC, low byte first", "[onewire]")
{
    constexpr uint32_t BYTE_MASK = 0xFF;
    const std::vector<uint8_t> data{0x0F, 0xAA, 0x00, 0x55, 0xF0, 0x01};
    const uint32_t inverted = ~referenceCrc(data, CRC16_POLYNOMIAL, CRC16_WIDTH);
    std::array<uint8_t, 2> received{static_cast<uint8_t>(inverted & BYTE_MASK),
                                    static_cast<uint8_t>((inverted >> BITS_PER_BYTE) & BYTE_MASK)};

    REQUIRE(OneWire::OneWireCheckCRC16(data.data(), static_cast<uint16_t>(data.size()), received.data()));

    received[1] ^= 1;
    REQUIRE_FALSE(OneWire::OneWireCheckCRC16(data.data(), static_cast<uint16_t>(data.size()), received.data()));
}
