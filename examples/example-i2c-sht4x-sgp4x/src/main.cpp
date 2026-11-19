/*
 * example-i2c-sht4x-sgp4x - SHT4x and SGP4x measurement example for the LPC1115 and the RP2350.
 *
 * Reads a SHT4x (temperature, humidity) and a SGP4x (VOC/NOx) on the I2C bus of the sblib (I2cMaster, 100 kHz) and
 * prints one line per event, the same lines on both MCUs, so that the logs of both boards can be compared:
 *   SBI2C <event> <key>=<value> ...
 * Events: start, the detection of both sensors, one line per fault case and one line per measurement cycle (every
 * second, the gas index algorithm needs a sampling interval of 1 s). No KNX stack, own main().
 *
 * The output is the only platform specific part (block "Output" below): LPC1115 sblib serial on PIO1_6/PIO1_7
 * (SWD/JTAG connector, as examples/example-i2c-sgp4x), RP2350 Pico SDK stdio on UART1 of the board header
 * (PIN_TX GPIO8, PIN_RX GPIO9), both 115200 8N1.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/platform.h"
#include "sblib/i2c_master.h"
#include "sblib/timer.h"
#include "sblib/i2c/SGP4x.h"
#include "sblib/i2c/SHT4x.h"

#include <stdint.h>

/*
 * Output
 * outputInit() starts the time base and the serial output, outputLine() prints one line with line end.
 */
#if defined(SBLIB_PLATFORM_LPC11XX)
#   include "sblib/io_pin_names.h"
#   include "sblib/serial.h"

namespace
{
    constexpr char PlatformName[] = "LPC1115";

    void outputInit()
    {
        // millis() and delay() of the sblib, as lib_setup() in sblib/src/main.cpp
        SysTick_Config(SystemCoreClock / 1000);
        serial.setRxPin(PIO1_6); // @ swd/jtag connector
        serial.setTxPin(PIO1_7); // @ swd/jtag connector
        serial.begin(SERIAL_BAUD_RATE_115200);
    }

    void outputLine(const char* line)
    {
        serial.println(line);
    }
} // namespace
#elif defined(SBLIB_PLATFORM_RP2350)
#   include "sblib/io_pin_names.h"

#   include <cstdio>

#   include "pico/stdlib.h"

static_assert(PIN_TX == PICO_DEFAULT_UART_TX_PIN && PIN_RX == PICO_DEFAULT_UART_RX_PIN, "debug UART pins");

namespace
{
    constexpr char PlatformName[] = "RP2350";

    void outputInit()
    {
        // The Pico SDK runtime starts the clocks and the timer before main()
        stdio_init_all();
    }

    void outputLine(const char* line)
    {
        std::puts(line);
    }
} // namespace
#endif

#ifndef EXAMPLE_VERSION
#   define EXAMPLE_VERSION "unknown"
#endif

namespace
{
    constexpr I2cMasterSpeed I2cSpeed = I2cMasterSpeed::Standard100kHz;
    constexpr uint32_t CycleMs = 1000; ///< Measurement cycle, sampling interval of the gas index algorithm

    // SHT4x data sheet (version 6, February 2023)
    constexpr uint8_t Sht4xAddress = 0x44;     ///< SHT41-AD1B, table 11
    constexpr uint8_t Sht4xMeasureHigh = 0xFD; ///< Measure T and RH with high precision, table 8
    constexpr uint8_t Sht4xReadSerial = 0x89;  ///< Read the serial number, table 8
    constexpr uint32_t Sht4xMeasureMs = 10;    ///< Longer than a high precision measurement (max. 8.3 ms, table 5)

    /**
     * Address without a slave for the fault cases. Not 0x50: the IO module (io-16x-fused-fm.sch) has the place U3
     * for the optional EEPROM MCP24AA32 on SCL/SDA, whose address lies in 0x50..0x57. The sensor board has the
     * SHT41 at 0x44 and the SGP4x at 0x59, the Pico 2 test board has no other slave on I2C0. 0x30 is not used by
     * any of them nor by a driver of sblib/src/i2c and is not a reserved address (0x00..0x07, 0x78..0x7F).
     */
    constexpr uint8_t FreeAddress = 0x30;

    SHT4xClass sht4x;
    SGP4xClass sgp4x;

    /**
     * One output line, filled with the add...() functions and printed with print().
     */
    class Line
    {
    public:
        explicit Line(const char* event)
        {
            add("SBI2C ");
            add(event);
        }

        void add(const char* text)
        {
            while ((*text != '\0') && (length < (sizeof(buffer) - 1)))
            {
                buffer[length] = *text;
                ++length;
                ++text;
            }
            buffer[length] = '\0';
        }

        void key(const char* name)
        {
            add(" ");
            add(name);
            add("=");
        }

        void addUnsigned(uint32_t value)
        {
            char digits[11];
            uint8_t count = 0;
            do
            {
                digits[count] = static_cast<char>('0' + (value % 10));
                ++count;
                value /= 10;
            }
            while (value != 0);
            char text[2] = {0, 0};
            while (count > 0)
            {
                --count;
                text[0] = digits[count];
                add(text);
            }
        }

        void addSigned(int32_t value)
        {
            if (value < 0)
            {
                add("-");
                addUnsigned(static_cast<uint32_t>(-(value + 1)) + 1);
            }
            else
            {
                addUnsigned(static_cast<uint32_t>(value));
            }
        }

        void addHex(uint32_t value, uint8_t digits)
        {
            static constexpr char HexDigits[] = "0123456789ABCDEF";
            char text[2] = {0, 0};
            add("0x");
            while (digits > 0)
            {
                --digits;
                text[0] = HexDigits[(value >> (4 * digits)) & 0xF];
                add(text);
            }
        }

        /**
         * Add a value with two decimals, rounded, e.g. 23.46 or -0.05.
         */
        void addCenti(float value)
        {
            int32_t centi;
            if (value < 0)
            {
                centi = static_cast<int32_t>(value * 100.0f - 0.5f);
            }
            else
            {
                centi = static_cast<int32_t>(value * 100.0f + 0.5f);
            }
            uint32_t magnitude;
            if (centi < 0)
            {
                add("-");
                magnitude = static_cast<uint32_t>(-centi);
            }
            else
            {
                magnitude = static_cast<uint32_t>(centi);
            }
            addUnsigned(magnitude / 100);
            add(".");
            if ((magnitude % 100) < 10)
            {
                add("0");
            }
            addUnsigned(magnitude % 100);
        }

        void print() const
        {
            outputLine(buffer);
        }

    private:
        char buffer[320] = {}; ///< Longest line: cycle line with all values at their maximum length, 293 characters
        uint32_t length = 0;
    };

    const char* resultName(I2cMasterResult result)
    {
        switch (result)
        {
            case I2cMasterResult::Ok:
                return "Ok";
            case I2cMasterResult::AddressNak:
                return "AddressNak";
            case I2cMasterResult::DataNak:
                return "DataNak";
            case I2cMasterResult::ArbitrationLost:
                return "ArbitrationLost";
            case I2cMasterResult::BusError:
                return "BusError";
            case I2cMasterResult::Timeout:
                return "Timeout";
            case I2cMasterResult::InvalidParameter:
                return "InvalidParameter";
        }
        return "unknown";
    }

    const char* resultName(SGP4xResult result)
    {
        switch (result)
        {
            case SGP4xResult::invalidByteCount:
                return "invalidByteCount";
            case SGP4xResult::invalidCommandBuffer:
                return "invalidCommandBuffer";
            case SGP4xResult::vocPixelError:
                return "vocPixelError";
            case SGP4xResult::noxPixelError:
                return "noxPixelError";
            case SGP4xResult::crc8Mismatch:
                return "crc8Mismatch";
            case SGP4xResult::sendError:
                return "sendError";
            case SGP4xResult::readError:
                return "readError";
            case SGP4xResult::success:
                return "success";
        }
        return "unknown";
    }

    const char* resultName(bool ok)
    {
        if (ok)
        {
            return "ok";
        }
        return "fail";
    }

    /**
     * Product of a SGP4x feature set (SGP4xClass::readFeatureSet(), command 0x202F).
     * Source: comment of Sgp4xCommand::featureSet in sblib/inc/sblib/i2c/SGP4x.h, the low byte is the feature set
     * version, 0x40 is a SGP40 (0x0240 read from a SGP40). The SGP40 data sheet (version 1.2, February 2022) does not
     * document the command, and there is no source for the value of a SGP41, so every other value is "unknown";
     * the output shows the value of a SGP41.
     */
    const char* sgp4xType(uint16_t featureSet)
    {
        if ((featureSet & 0xFF) == 0x40)
        {
            return "SGP40";
        }
        return "unknown";
    }

    void printStart()
    {
        Line line("start");
        line.key("platform");
        line.add(PlatformName);
        line.key("version");
        line.add(EXAMPLE_VERSION);
        line.key("i2c_hz");
        line.addUnsigned(static_cast<uint32_t>(I2cSpeed));
        line.key("core_hz");
        line.addUnsigned(SystemCoreClock);
        line.print();
    }

    /**
     * Detection: serial numbers of both sensors and the feature set of the SGP4x. The SGP4x driver uses the SGP41
     * commands (conditioning 0x2612 in init(), measureRaw 0x2619); each command prints its SGP4xResult, so that the
     * output shows how a SGP40 answers them. Each line in its own block, so that only one Line is on the stack.
     */
    void detectSensors()
    {
        {
            Line shtInit("sht4x_init");
            shtInit.key("result");
            shtInit.add(resultName(sht4x.init()));
            shtInit.print();
        }

        {
            const uint32_t shtSerial = sht4x.getSerialnumber();
            Line shtSerialLine("sht4x_serial");
            shtSerialLine.key("result");
            shtSerialLine.add(resultName(shtSerial != 0));
            shtSerialLine.key("serial");
            shtSerialLine.addHex(shtSerial, 8);
            shtSerialLine.print();
        }

        {
            Line sgpInit("sgp4x_init");
            sgpInit.key("result");
            sgpInit.add(resultName(sgp4x.init(CycleMs)));
            sgpInit.print();
        }

        {
            const SGP4xResult featureResult = sgp4x.readFeatureSet();
            Line feature("sgp4x_feature_set");
            feature.key("result");
            feature.add(resultName(featureResult));
            feature.key("value");
            feature.addHex(sgp4x.getFeatureSet(), 4);
            feature.key("type");
            if (featureResult == SGP4xResult::success)
            {
                feature.add(sgp4xType(sgp4x.getFeatureSet()));
            }
            else
            {
                feature.add("unknown");
            }
            feature.print();
        }

        {
            Line selfTest("sgp4x_self_test");
            selfTest.key("result");
            selfTest.add(resultName(sgp4x.executeSelfTest()));
            selfTest.print();
        }

        {
            uint8_t serialNumber[SGP4xClass::maxSerialNumberLength] = {};
            const SGP4xResult serialResult = sgp4x.getSerialnumber(serialNumber, sizeof(serialNumber));
            Line sgpSerial("sgp4x_serial");
            sgpSerial.key("result");
            sgpSerial.add(resultName(serialResult));
            sgpSerial.key("serial");
            sgpSerial.add("0x");
            for (const uint8_t byte : serialNumber)
            {
                static constexpr char HexDigits[] = "0123456789ABCDEF";
                const char text[3] = {HexDigits[byte >> 4], HexDigits[byte & 0xF], 0};
                sgpSerial.add(text);
            }
            sgpSerial.print();
        }
    }

    /**
     * Print the result of a fault case. pass=1 only if the result is the expected one and the precondition of the
     * case was met (e.g. the calls to the SHT4x before or after the NAK returned Ok), so that a missing sensor does
     * not pass.
     */
    void printFault(Line& line, I2cMasterResult result, I2cMasterResult expected, bool preconditionOk)
    {
        line.key("result");
        line.add(resultName(result));
        line.key("expect");
        line.add(resultName(expected));
        line.key("pass");
        line.addUnsigned((result == expected) && preconditionOk);
        line.print();
    }

    /**
     * Fault cases, once after the start, with the I2cMaster calls without retry. Expected results: i2c_master.h
     * (enum I2cMasterResult, file comment) and the file comment of sblib/src/rp2350/i2c_master.cpp.
     */
    void runFaultCases()
    {
        // Each case in its own block, so that only one Line is on the stack
        uint8_t data[6] = {};

        // 1. Read from an address without a slave
        {
            Line freeAddress("fault");
            freeAddress.key("case");
            freeAddress.add("address_nak");
            freeAddress.key("addr");
            freeAddress.addHex(FreeAddress, 2);
            printFault(freeAddress, i2cMaster.read(FreeAddress, data, 1), I2cMasterResult::AddressNak, true);
        }

        // 2. Address NAK directly after a successful read (the RP2350 read returns before its STOP).
        //    Successful read: serial number of the SHT4x, then at once a read from the free address.
        {
            const I2cMasterResult serialWrite = i2cMaster.write(Sht4xAddress, &Sht4xReadSerial, 1);
            delay(Sht4xMeasureMs);
            const I2cMasterResult serialRead = i2cMaster.read(Sht4xAddress, data, sizeof(data));
            const I2cMasterResult afterRead = i2cMaster.read(FreeAddress, data, 1);
            Line nakAfterRead("fault");
            nakAfterRead.key("case");
            nakAfterRead.add("address_nak_after_read");
            nakAfterRead.key("write");
            nakAfterRead.add(resultName(serialWrite));
            nakAfterRead.key("read");
            nakAfterRead.add(resultName(serialRead));
            printFault(nakAfterRead, afterRead, I2cMasterResult::AddressNak,
                       (serialWrite == I2cMasterResult::Ok) && (serialRead == I2cMasterResult::Ok));
        }

        // 3. Address NAK of a busy slave: the SHT4x does not acknowledge a read header while it measures (section
        //    4.1 of the data sheet). Read at once after the measurement command, then fetch the result.
        {
            const I2cMasterResult measureWrite = i2cMaster.write(Sht4xAddress, &Sht4xMeasureHigh, 1);
            const I2cMasterResult busyRead = i2cMaster.read(Sht4xAddress, data, sizeof(data));
            delay(Sht4xMeasureMs);
            const I2cMasterResult drainRead = i2cMaster.read(Sht4xAddress, data, sizeof(data));
            Line busy("fault");
            busy.key("case");
            busy.add("address_nak_busy");
            busy.key("write");
            busy.add(resultName(measureWrite));
            busy.key("drain");
            busy.add(resultName(drainRead));
            printFault(busy, busyRead, I2cMasterResult::AddressNak,
                       (measureWrite == I2cMasterResult::Ok) && (drainRead == I2cMasterResult::Ok));
        }

        // 4. Data NAK on the last byte of writeRead(): neither the SHT4x nor the SGP4x data sheet names a written
        //    byte that the sensor does not acknowledge, so the case cannot be caused with these sensors.
        {
            Line dataNak("fault");
            dataNak.key("case");
            dataNak.add("data_nak_write_read");
            dataNak.key("result");
            dataNak.add("skipped");
            dataNak.key("reason");
            dataNak.add("no_trigger");
            dataNak.print();
        }
    }

    /**
     * CRC-8 of a SHT4x data word, SHT4x data sheet section 4.4, table 7: polynomial 0x31 (x^8 + x^5 + x^4 + 1),
     * initialization 0xFF, no reflection, final XOR 0x00, CRC(0xBEEF) = 0x92.
     */
    uint8_t sht4xCrc8(const uint8_t* data)
    {
        uint8_t crc = 0xFF;
        for (uint8_t i = 0; i < 2; ++i)
        {
            crc ^= data[i];
            for (uint8_t bit = 0; bit < 8; ++bit)
            {
                if ((crc & 0x80) != 0)
                {
                    crc = static_cast<uint8_t>((crc << 1) ^ 0x31);
                }
                else
                {
                    crc = static_cast<uint8_t>(crc << 1);
                }
            }
        }
        return crc;
    }

    // Running error counters of the measurement cycles, since the start
    uint32_t i2cErrors = 0;    ///< Direct I2cMaster calls without Ok
    uint32_t crcErrors = 0;    ///< Data words of the direct SHT4x measurement with a wrong CRC
    uint32_t driverErrors = 0; ///< Calls of the SHT4x and SGP4x drivers that failed

    /**
     * SHT4x measurement with the I2cMaster calls without retry (the drivers use the ...WithRetry() calls, which
     * hide a transfer that only succeeds in the second attempt): command 0xFD, wait, read 6 bytes, check both CRCs.
     * Adds raw_w, raw_r and crc to the line; raw_r and crc are "none" if the command was not acknowledged.
     */
    void measureSht4xDirect(Line& line)
    {
        uint8_t data[6] = {};
        const I2cMasterResult writeResult = i2cMaster.write(Sht4xAddress, &Sht4xMeasureHigh, 1);
        line.key("raw_w");
        line.add(resultName(writeResult));
        if (writeResult != I2cMasterResult::Ok)
        {
            ++i2cErrors;
            line.key("raw_r");
            line.add("none");
            line.key("crc");
            line.add("none");
            return;
        }

        delay(Sht4xMeasureMs);
        const I2cMasterResult readResult = i2cMaster.read(Sht4xAddress, data, sizeof(data));
        line.key("raw_r");
        line.add(resultName(readResult));
        line.key("crc");
        if (readResult != I2cMasterResult::Ok)
        {
            ++i2cErrors;
            line.add("none");
            return;
        }

        bool crcOk = true;
        for (uint8_t word = 0; word < sizeof(data); word += 3)
        {
            if (sht4xCrc8(&data[word]) != data[word + 2])
            {
                ++crcErrors;
                crcOk = false;
            }
        }
        if (crcOk)
        {
            line.add("ok");
        }
        else
        {
            line.add("fail");
        }
    }

    float cropped(float value, float minimum, float maximum)
    {
        if (value < minimum)
        {
            return minimum;
        }
        if (value > maximum)
        {
            return maximum;
        }
        return value;
    }

    void measure(uint32_t cycle)
    {
        Line line("cycle");
        line.key("n");
        line.addUnsigned(cycle);
        line.key("ms");
        line.addUnsigned(millis());

        const bool shtOk = sht4x.measureHighPrecision();
        if (!shtOk)
        {
            ++driverErrors;
        }
        line.key("sht");
        line.add(resultName(shtOk));
        line.key("t");
        line.addCenti(sht4x.getTemperature());
        line.key("rh");
        line.addCenti(sht4x.getHumidity());

        measureSht4xDirect(line);

        // Compensation with the SHT4x values, without them the default values of the driver (50 %RH, 25 degC).
        // The driver converts them to uint16_t ticks: crop them to the input range of the measurement command, SGP40
        // data sheet table 10 (0..100 %RH, -45..130 degC). The SHT4x can give RH outside 0..100 %, its data sheet
        // section 4.6 recommends cropping. The output rh and t stay uncropped.
        const float humidity = cropped(sht4x.getHumidity(), 0.0f, 100.0f);
        const float temperature = cropped(sht4x.getTemperature(), -45.0f, 130.0f);
        const SGP4xResult sgpResult = sgp4x.measureRawSignal(humidity, temperature, shtOk);
        if (sgpResult != SGP4xResult::success)
        {
            ++driverErrors;
        }
        line.key("sgp");
        line.add(resultName(sgpResult));
        line.key("comp");
        line.addUnsigned(shtOk);
        line.key("voc_raw");
        line.addSigned(sgp4x.getRawVocValue());
        line.key("nox_raw");
        line.addSigned(sgp4x.getRawNoxValue());
        line.key("voc_index");
        line.addSigned(sgp4x.getVocIndexValue());
        line.key("nox_index");
        line.addSigned(sgp4x.getNoxIndexValue());
        line.key("err_i2c");
        line.addUnsigned(i2cErrors);
        line.key("err_crc");
        line.addUnsigned(crcErrors);
        line.key("err_drv");
        line.addUnsigned(driverErrors);
        line.print();
    }
} // namespace

int main()
{
    outputInit();
    i2cMaster.init(I2cSpeed);
    printStart();
    detectSensors();
    runFaultCases();

    uint32_t cycle = 0;
    uint32_t nextMs = millis();
    while (true)
    {
        if (static_cast<int32_t>(millis() - nextMs) >= 0)
        {
            nextMs += CycleMs;
            ++cycle;
            measure(cycle);
        }
    }
}
