/*
 *  dht.h - Digital-output Humidity and Temperature Sensors
 *
 *  Copyright (c) 2015 Erkan Colak <erkanc@gmx.de>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as published
 *  by the Free Software Foundation.
 */

#include <sblib/sensors/dht.h>
#include <sblib/timer.h>
#include <sblib/digital_pin.h>
#include <sblib/internal/pin_interrupt_pause.h>
#include <cmath>

namespace
{
    constexpr uint8_t DATA_BITS = 40;    //!< bits of a telegram: humidity, temperature (2 bytes each) and checksum
    constexpr uint8_t BITS_PER_BYTE = 8; //!< most significant bit first
} // namespace


/*****************************************************************************
** Function name:  DHTInit
**
** Descriptions:   Initialize the DHT
**
** parameters:     PORT and DHT Type
**
** Returned value: none
**
*****************************************************************************/
void DHT::DHTInit(const int pin, const int DHTtype)
{
    this->_pin = pin;
    this->_DHTtype = DHTtype;
    this->_lastReadTime = -2000;
    this->_lastError = ERROR_NONE;
    this->_lastHumidity = 0;
    this->_lastTemperature = 0;
    this->_maxcycles = microsecondsToClockCycles(1000);

    pinMode(this->_pin, INPUT | PULL_UP); // set up the pins!
}

/*****************************************************************************
** Function name:  readData
**
** Descriptions:   Read the Temperature and Humidity
**
** parameters:     bForceRead, to ignore the internal DHT TIMER
**
** Returned value: true on success. Check: _lastHumidity and _lastTemperature
**                 false on error. Check _lastError for reason.
**
*****************************************************************************/
bool DHT::readData(const bool bForceRead)
{
    bool bRet = false;
    this->_lastError = ERROR_NONE;
    const int currenttime = millis();
    if (!bForceRead && ((currenttime - this->_lastReadTime) < 2000))
    {
        this->_lastError = ERROR_TIMER_NOT_REACHED;
        return bRet;
    }

    this->_lastReadTime = currenttime;
    // Reset 40 bits of received data to zero.
    this->DHT_data[0] = this->DHT_data[1] = this->DHT_data[2] = this->DHT_data[3] = this->DHT_data[4] = 0;
    // High impedance state to let pull-up raise data line level and start the reading process.
    digitalWrite(_pin, 1);
    delay(1);
    // First set data line low for 20 milliseconds.
    pinMode(_pin, OUTPUT);
    digitalWrite(_pin, 0);
    if (this->_DHTtype == DHT22)
    {
        delayMicroseconds(1100);
    }
    else
    {
        delay(20);
    }

    {
        // Turn off the pin interrupt temporarily, its state from before is restored at the end of this block.
        // This section timings are critical.
        const PinInterruptPause pause(_pin);
        // End the start signal by setting data line high for 40 microseconds.
        digitalWrite(_pin, 1);
        delayMicroseconds(55);
        // Now start reading the data line to get the value from the DHT sensor.
        pinMode(_pin, INPUT | PULL_UP);
        // Delay a bit to let sensor pull data line low.
        delayMicroseconds(10);

        if (this->expectPulse(0) == 0)
        {
            // First expect a low signal for ~80 microseconds followed by a high signal for ~80 microseconds again.
            this->_lastError = ERROR_DATA_TIMEOUT;
            return bRet;
        }

        if (this->expectPulse(1) == 0)
        {
            this->_lastError = ERROR_NOT_PRESENT;
            return bRet;
        }

        // Each bit is a low of ~50 microseconds and a high, which is shorter (0) or longer (1) than the low. The
        // bit is evaluated before the next low, the counts are kept in full (up to _maxcycles, the clock cycles of
        // 1000 us: above 65535 for a clock above 65.5 MHz).
        for (uint8_t bit = 0; bit < DATA_BITS; ++bit)
        {
            const uint32_t lowCycles = expectPulse(0);
            const uint32_t highCycles = expectPulse(1);
            if ((lowCycles == 0) || (highCycles == 0))
            {
                _lastError = ERROR_DATA_TIMEOUT;
                return bRet;
            }
            DHT_data[bit / BITS_PER_BYTE] <<= 1;
            if (highCycles > lowCycles)
            {
                DHT_data[bit / BITS_PER_BYTE] |= 1;
            }
        }
        // Timing critical code is now complete, the pin interrupt is restored here.
    }

    // All 40 bits are read, every error returned above. Check that the checksum matches.
    if (this->DHT_data[4] != ((unsigned)(this->DHT_data[0] + this->DHT_data[1] + this->DHT_data[2] + this->DHT_data[3]) & 0xFF))
    {
        this->_lastError = ERROR_CHECKSUM;
        return bRet;
    }
    if (this->_DHTtype == DHT22)
    {
        if (this->DHT_data[2] & 0x80)
        {
            this->_lastTemperature = (((0x7F & this->DHT_data[2]) << 8) + this->DHT_data[3]) * -10;
        }
        else
        {
            this->_lastTemperature = ((this->DHT_data[2] << 8) + this->DHT_data[3]) * 10;
        }
        this->_lastHumidity = ((this->DHT_data[0] << 8) + this->DHT_data[1]) * 10;
    }
    else
    {
        if (this->DHT_data[2] & 0x80)
        {
            this->_lastTemperature = ((0x7F & this->DHT_data[2]) * -100);
        }
        else
        {
            this->_lastTemperature = this->DHT_data[2] * 100;
        }
        this->_lastHumidity = this->DHT_data[0] * 100;
    }
    this->_lastTemperature = this->_lastTemperature / 100;
    this->_lastHumidity = this->_lastHumidity / 100;

    bRet = true;
    return bRet;
}

/*****************************************************************************
** Function name:  ConvertTemperature
**
** Descriptions:  Will Converter _lastTemperatur to given scale
**
** parameters:    eScale: FARENHEIT | KELVIN | CELSIUS
**
** Returned value: Converter value
**
*****************************************************************************/
float DHT::ConvertTemperature(const eScale Scale) const
{
    if (Scale == FARENHEIT)
        return (this->_lastTemperature * 9 / 5 + 32);
    else if (Scale == KELVIN)
        return (this->_lastTemperature + 273.15f);
    else
        return this->_lastTemperature;
}

/*****************************************************************************
** Function name:  expectPulse
**
** Descriptions:
**
** parameters:
**
** Returned value:
**
*****************************************************************************/
uint32_t DHT::expectPulse(const bool level) const
{
    uint32_t count = 0;
    while (digitalRead(_pin) == level)
    {
        if (count++ >= this->_maxcycles)
        {
            return 0; // Exceeded timeout, fail.
        }
    }
    return count;
}

/*****************************************************************************
** Function name:  CalcdewPointFast
**
** Descriptions:  Calculate the Dew Point. %x faster than dewPoint().
**                Delta max = 0.6544 wrt dewPoint()
**                reference: http://en.wikipedia.org/wiki/Dew_point
**
** parameters:    celsius and humidity
**
** Returned value: Dew Point
**
*****************************************************************************/
float DHT::CalcdewPointFast(const float celsius, const float humidity)
{
    const float temp = (17.271f * celsius) / (237.7f + celsius) + logf(humidity / 100.0f);
    return ((237.7f * temp) / (17.271f - temp));
}

/*****************************************************************************
** Function name:  CalcdewPointFast
**
** Descriptions:  Calculate the Dew Point. dewPoint function NOAA
**                reference: http://wahiduddin.net/calc/density_algorithms.htm
**
** parameters:    celsius and humidity
**
** Returned value: Dew Point
**
*****************************************************************************/
/*
float DHT::CalcdewPoint(float celsius, float humidity)
{
  float T= ( logf( powf( 10.f, (( (-7.90298f * (373.15f/(273.15f + celsius)-1.f)) ) +
           ( 5.02808f * log10f( 373.15f/(273.15f + celsius)) ) +
           ( -1.3816e-7f * (powf( 10.f, (11.344f*(1.f-1.f/373.15f/(273.15f + celsius))))-1.f) ) +
           ( 8.1328e-3f * (powf( 10.f,(-3.49149f*(373.15f/(273.15f + celsius)-1.f)))-1.f) ) +
           ( log10f( 1013.246f)) ))-3.f) * humidity/0.61078f); // temp var
  return (241.88f * T) / (17.558f - T);
}
*/
