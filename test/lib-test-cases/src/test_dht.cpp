/**
 * Unit tests of DHT (sblib/src/sensors/dht.cpp) with a model of the sensor line at the pin
 *
 * The driver sends the start signal (line driven low, then high) and releases the line. The sensor answers with
 * pulses: a response low and high, then per bit a low and a high, whose length is the bit. The driver measures each
 * pulse in DHT::expectPulse() as the number of passes of a loop, in which digitalRead() sees the level of the pulse.
 *
 * These passes have no wait, so the model cannot run in the wait hooks as the 1-Wire line of test_onewire.cpp. For
 * these tests dht.cpp is compiled with a call of a __asan_* function before each of its loads and stores
 * (-fsanitize=address in outline mode without its runtime, test/lib-test-cases/CMakeLists.txt, as for the memory access
 * profile in test/sblib/inc/access_profile.h); this file implements them. Before each load of the word of MASKED_ACCESS
 * that digitalRead() reads for the pin, the model puts the level of the line there: one read is one pass.
 *
 * expectPulse() needs the first read of the next pulse to see the end of its pulse, and the expectPulse() of the
 * next pulse reads anew. The model therefore gives each pulse after the first one read more: the driver counts the
 * passes of each pulse as given. The waits (delay(), delayMicroseconds()) serve the model to see the start signal,
 * and the system time to advance in delay().
 *
 * The times of the pulses are the ones of the data sheets, one pass per microsecond unless a test says otherwise;
 * the driver only compares the counts of a bit with each other.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/digital_pin.h>
#include <sblib/platform.h>
#include <sblib/sensors/dht.h>

#include <system_time_simulator.h>
#include <wait_hook.h>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    /// Pin of the line in these tests, a GPIO pin of port 0 without other use in the tests
    constexpr uint32_t LINE_PIN = PIO0_7;

    // Times of the answer in microseconds: response 80 us low and 80 us high, each bit starts with 50 us low, a high
    // of 26-28 us is a 0, of 70 us a 1 (DHT22/AM2302 data sheet, Aosong, "Single-bus" steps 2 and 3). After the last
    // bit the sensor pulls the line low for 50 us, then the pull-up holds it high (DHT11 data sheet, Aosong, the same
    // times for the response and the bits).
    constexpr uint32_t RESPONSE_LOW_US = 80;
    constexpr uint32_t RESPONSE_HIGH_US = 80;
    constexpr uint32_t BIT_LOW_US = 50;
    constexpr uint32_t BIT_0_HIGH_US = 26;
    constexpr uint32_t BIT_1_HIGH_US = 70;
    constexpr uint32_t END_LOW_US = 50;

    /// Passes of the loop in expectPulse() per microsecond of a pulse, if a test gives no other value
    constexpr uint32_t PASSES_PER_US = 1;

    constexpr uint32_t BITS_PER_BYTE = 8;
    /// 40 bits: humidity high and low byte, temperature high and low byte, checksum (DHT22 data sheet; DHT11: integer
    /// and decimal byte each)
    constexpr size_t TELEGRAM_BYTES = 5;
    constexpr size_t CHECKSUM_BYTE = 4;

    /// Bit 15 of the temperature of the DHT22 is the sign (DHT22 data sheet, example "1000 0000 0110 0101" = -10.1)
    constexpr uint8_t TEMPERATURE_SIGN_Msk = 0x80;

    using Telegram = std::array<uint8_t, TELEGRAM_BYTES>;

    /// A pulse of the sensor: its level and the passes the driver counts in it
    struct Pulse
    {
        bool high;
        uint32_t passes;
    };

    using Pulses = std::vector<Pulse>;

    /// @return The checksum of a telegram: the last 8 bits of the sum of the first four bytes (DHT22 data sheet).
    uint8_t checksum(const Telegram& telegram)
    {
        uint32_t sum = 0;
        for (size_t i = 0; i < CHECKSUM_BYTE; i++)
        {
            sum += telegram[i];
        }
        return static_cast<uint8_t>(sum);
    }

    /// @return The telegram with the four data bytes and their checksum.
    Telegram withChecksum(const uint8_t byte0, const uint8_t byte1, const uint8_t byte2, const uint8_t byte3)
    {
        Telegram telegram{byte0, byte1, byte2, byte3, 0};
        telegram[CHECKSUM_BYTE] = checksum(telegram);
        return telegram;
    }

    /**
     * @brief The answer of the sensor with @p telegram, most significant bit first (DHT22 data sheet).
     *
     * @param passesPerUs Passes of the loop in expectPulse() per microsecond.
     */
    Pulses answer(const Telegram& telegram, const uint32_t passesPerUs = PASSES_PER_US)
    {
        Pulses pulses{{false, RESPONSE_LOW_US * passesPerUs}, {true, RESPONSE_HIGH_US * passesPerUs}};
        for (const uint8_t byte: telegram)
        {
            for (uint32_t bit = BITS_PER_BYTE; bit > 0; bit--)
            {
                pulses.push_back({false, BIT_LOW_US * passesPerUs});
                uint32_t highUs = BIT_0_HIGH_US;
                if (((byte >> (bit - 1)) & 1) != 0)
                {
                    highUs = BIT_1_HIGH_US;
                }
                pulses.push_back({true, highUs * passesPerUs});
            }
        }
        pulses.push_back({false, END_LOW_US * passesPerUs});
        return pulses;
    }

    class DhtLineModel;
    /// The model the __asan_* functions below serve, nullptr if there is none
    DhtLineModel* activeLine = nullptr;

    /**
     * @brief The line at LINE_PIN with a sensor on it, see the file comment.
     *
     * Installed for the lifetime of the object, with the system time running in the waits; it releases the pin
     * when created and when destroyed.
     */
    class DhtLineModel
    {
    public:
        /**
         * @param pulses     The answer of the sensor to the start signal.
         * @param highAfter  The level of the line after the answer: true for the pull-up, false for a line that is
         *                   held low.
         */
        explicit DhtLineModel(Pulses pulses, const bool highAfter = true) :
            pulses(std::move(pulses)),
            highAfter(highAfter),
            hook([this](bool) { return step(); })
        {
            releasePin();
            setLine(true);
            time.start();
            activeLine = this;
        }

        ~DhtLineModel()
        {
            activeLine = nullptr;
            releasePin();
            setLine(false);
        }

        DhtLineModel(const DhtLineModel&) = delete;
        DhtLineModel& operator=(const DhtLineModel&) = delete;

        /// @return true if the interrupt of the pin is enabled (GPIOnIE, UM10398 Table 179).
        [[nodiscard]] static bool interruptEnabled() { return (port()->IE & mask()) != 0; }

        /// @return true if the interrupt of the pin was enabled in a read of the line since the model was created.
        [[nodiscard]] bool interruptEnabledInRead() const { return interruptInRead; }

        /// @return The number of reads of the line after the start signal.
        [[nodiscard]] size_t reads() const { return readCount; }

        /// @return true if the driver read the whole answer, up to the first read of the last pulse.
        [[nodiscard]] bool answerRead() const { return (pulse + 1) >= pulses.size(); }

        /// Called before each load of the instrumented dht.cpp
        void load(const volatile void* address)
        {
            if ((address != dataWord()) || driven() || !startSeen)
            {
                return;
            }
            interruptInRead = interruptInRead || interruptEnabled();
            setLine(nextLevel());
            readCount++;
        }

    private:
        Pulses pulses;
        bool highAfter;
        bool startSeen = false;
        bool interruptInRead = false;
        size_t pulse = 0;          //!< index of the pulse of the next read
        uint32_t readsInPulse = 0; //!< reads of this pulse so far
        size_t readCount = 0;
        WaitHook hook; //!< installed when the state above is ready, before the system time
        SystemTimeSimulator time;

        static LPC_GPIO_TypeDef* port() { return LPC_GPIO0; }

        static uint32_t mask() { return digitalPinToBitMask(LINE_PIN); }

        /// @return The word of MASKED_ACCESS that digitalRead() reads for LINE_PIN (digital_pin.h)
        static const volatile void* dataWord() { return &port()->MASKED_ACCESS[mask()]; }

        static bool driven() { return (port()->DIR & mask()) != 0; }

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

        /// The level of the line in this read; each pulse after the first gets one read more (see the file comment)
        bool nextLevel()
        {
            if (pulse >= pulses.size())
            {
                return highAfter;
            }
            const Pulse& current = pulses[pulse];
            uint32_t readsOfPulse = current.passes;
            if (pulse > 0)
            {
                readsOfPulse++;
            }
            readsInPulse++;
            if (readsInPulse >= readsOfPulse)
            {
                pulse++;
                readsInPulse = 0;
            }
            return current.high;
        }

        /// The start signal: the driver holds the line low in a wait; until then the pull-up holds it high
        bool step()
        {
            if (driven() && ((port()->MASKED_ACCESS[mask()] & mask()) == 0))
            {
                startSeen = true;
            }
            return false;
        }
    };

    void lineLoad(const volatile void* address)
    {
        if (activeLine != nullptr)
        {
            activeLine->load(address);
        }
    }

    /// Example of the DHT22 data sheet: 65.2 %RH, 35.1 degrees Celsius, checksum 0xEE
    constexpr Telegram DHT22_EXAMPLE{0x02, 0x8C, 0x01, 0x5F, 0xEE};
    constexpr float DHT22_EXAMPLE_HUMIDITY = 65.2f;
    constexpr float DHT22_EXAMPLE_TEMPERATURE = 35.1f;

    /// The temperature -10.1 degrees Celsius of the DHT22 data sheet with the humidity of DHT22_EXAMPLE
    const Telegram DHT22_NEGATIVE = withChecksum(0x02, 0x8C, TEMPERATURE_SIGN_Msk, 0x65);
    constexpr float DHT22_NEGATIVE_TEMPERATURE = -10.1f;

    /// A DHT11 telegram with 45 %RH and 23 degrees Celsius, decimal bytes 0 (DHT11 data sheet, data format)
    constexpr uint8_t DHT11_HUMIDITY = 45;
    constexpr uint8_t DHT11_TEMPERATURE = 23;
    const Telegram DHT11_TELEGRAM = withChecksum(DHT11_HUMIDITY, 0, DHT11_TEMPERATURE, 0);
} // namespace

// Called by the instrumented dht.cpp before each load and store, see the file comment. The parameter types are the
// ones of the built-in declarations of GCC (sanitizer.def), as in test/sblib/src/access_profile.cpp.
extern "C"
{
    void __asan_load1_noabort(void* address) { lineLoad(address); }
    void __asan_load2_noabort(void* address) { lineLoad(address); }
    void __asan_load4_noabort(void* address) { lineLoad(address); }
    void __asan_load8_noabort(void* address) { lineLoad(address); }
    void __asan_load16_noabort(void* address) { lineLoad(address); }
    void __asan_loadN_noabort(void* address, const intptr_t) { lineLoad(address); }
    void __asan_store1_noabort(void*) {}
    void __asan_store2_noabort(void*) {}
    void __asan_store4_noabort(void*) {}
    void __asan_store8_noabort(void*) {}
    void __asan_store16_noabort(void*) {}
    void __asan_storeN_noabort(void*, const intptr_t) {}
    void __asan_handle_no_return() {}
    void __asan_before_dynamic_init(const void*) {}
    void __asan_after_dynamic_init() {}
    void __asan_init() {}
    void __asan_version_mismatch_check_v8() {}
}

TEST_CASE("DHT: pin interrupt off while the pulses are read, afterwards as before the call", "[dht]")
{
    // A call of readData() with the line it runs on
    struct InterruptCase
    {
        const char* name;
        Pulses pulses;
        bool highAfter;
        bool success;
    };
    Telegram wrongChecksum = DHT22_EXAMPLE;
    wrongChecksum[CHECKSUM_BYTE]++;
    const std::vector<InterruptCase> cases{
            {"success", answer(DHT22_EXAMPLE), true, true},
            {"no sensor, line high", {}, true, false},
            {"line held low", {}, false, false},
            {"response, then no data", {{false, RESPONSE_LOW_US * PASSES_PER_US}}, true, false},
            {"checksum wrong", answer(wrongChecksum), true, false},
    };
    const bool enabledBefore = GENERATE(false, true);
    const InterruptCase& interruptCase = GENERATE_REF(from_range(cases));
    CAPTURE(interruptCase.name, enabledBefore);
    DhtLineModel line(interruptCase.pulses, interruptCase.highAfter);
    DHT dht;
    dht.DHTInit(LINE_PIN, DHT22);
    if (enabledBefore)
    {
        pinEnableInterrupt(LINE_PIN);
    }

    REQUIRE(dht.readData(true) == interruptCase.success);

    REQUIRE(line.reads() > 0);
    REQUIRE_FALSE(line.interruptEnabledInRead());
    REQUIRE(DhtLineModel::interruptEnabled() == enabledBefore);
}

TEST_CASE("DHT: no sensor answers, the line stays high", "[dht]")
{
    DhtLineModel line({});
    DHT dht;
    dht.DHTInit(LINE_PIN, DHT22);

    REQUIRE_FALSE(dht.readData(true));
    REQUIRE(dht._lastError != ERROR_NONE);
}

TEST_CASE("DHT: the line is held low, the response does not end", "[dht]")
{
    DhtLineModel line({}, false);
    DHT dht;
    dht.DHTInit(LINE_PIN, DHT22);

    REQUIRE_FALSE(dht.readData(true));
    REQUIRE(dht._lastError == ERROR_DATA_TIMEOUT);
}

TEST_CASE("DHT: response low, then the line stays high", "[dht]")
{
    DhtLineModel line({{false, RESPONSE_LOW_US * PASSES_PER_US}});
    DHT dht;
    dht.DHTInit(LINE_PIN, DHT22);

    REQUIRE_FALSE(dht.readData(true));
    REQUIRE(dht._lastError == ERROR_NOT_PRESENT);
}

TEST_CASE("DHT: wrong checksum", "[dht]")
{
    Telegram telegram = DHT22_EXAMPLE;
    telegram[CHECKSUM_BYTE]++;
    DhtLineModel line(answer(telegram));
    DHT dht;
    dht.DHTInit(LINE_PIN, DHT22);

    REQUIRE_FALSE(dht.readData(true));
    REQUIRE(dht._lastError == ERROR_CHECKSUM);
    REQUIRE(line.answerRead());
}

TEST_CASE("DHT22: telegram of the data sheet", "[dht]")
{
    DhtLineModel line(answer(DHT22_EXAMPLE));
    DHT dht;
    dht.DHTInit(LINE_PIN, DHT22);

    REQUIRE(dht.readData(true));
    REQUIRE(dht._lastError == ERROR_NONE);
    REQUIRE(line.answerRead());
    REQUIRE(dht._lastHumidity == Approx(DHT22_EXAMPLE_HUMIDITY));
    REQUIRE(dht._lastTemperature == Approx(DHT22_EXAMPLE_TEMPERATURE));
}

TEST_CASE("DHT22: negative temperature", "[dht]")
{
    DhtLineModel line(answer(DHT22_NEGATIVE));
    DHT dht;
    dht.DHTInit(LINE_PIN, DHT22);

    REQUIRE(dht.readData(true));
    REQUIRE(dht._lastHumidity == Approx(DHT22_EXAMPLE_HUMIDITY));
    REQUIRE(dht._lastTemperature == Approx(DHT22_NEGATIVE_TEMPERATURE));
}

TEST_CASE("DHT11: telegram with integer values", "[dht]")
{
    DhtLineModel line(answer(DHT11_TELEGRAM));
    DHT dht;
    dht.DHTInit(LINE_PIN, DHT11);

    REQUIRE(dht.readData(true));
    REQUIRE(dht._lastError == ERROR_NONE);
    REQUIRE(dht._lastHumidity == Approx(DHT11_HUMIDITY));
    REQUIRE(dht._lastTemperature == Approx(DHT11_TEMPERATURE));
}
