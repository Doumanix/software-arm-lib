/*
 * rp2350-smoke - minimal RP2350 build and board check for the sblib RP2350 port.
 *
 * Blinks PIN_RUN of the selected board (Pico 2 test board: on-board LED GPIO25), reads
 * its level back and prints a counter, millis(), the PROG button state and the PIN_RUN
 * level on the default UART (configured in CMakeLists.txt: UART1, TX GPIO8, RX GPIO9,
 * 115200 8N1). The PIN_RUN level changes with every line. Uses the sblib board header,
 * digital pin, interrupt and time functions. The KNX bus pins are not used.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/digital_pin.h"
#include "sblib/interrupt.h"
#include "sblib/io_pin_names.h"
#include "sblib/timer.h"

#include <cstdio>

#include "pico/stdlib.h"

static_assert(digitalPinToGpio(GPIO47) == 47, "GPIO encoding");
static_assert(digitalPinToPort(GPIO40) == PIO1 && digitalPinToPinNum(GPIO40) == 8, "GPIO bank encoding");
static_assert(digitalPinToIRQn(GPIO27) == IO_IRQ_BANK0, "GPIO interrupt");

#if defined(SBLIB_BOARD_RP2350_PICO2_TESTBOARD)
static_assert(PIN_EIB_TX == GPIO27 && PIN_EIB_RX == GPIO28 && PIN_PROG == GPIO22, "Pico 2 test board KNX pins");
static_assert(PIN_TX == PICO_DEFAULT_UART_TX_PIN && PIN_RX == PICO_DEFAULT_UART_RX_PIN, "debug UART pins");
static_assert(PIN_RUN == PICO_DEFAULT_LED_PIN, "run LED is the Pico 2 LED");
#endif

/**
 * @brief Time between two lines on the UART in milliseconds.
 */
constexpr unsigned int PRINT_INTERVAL_MS = 500;

int main()
{
    stdio_init_all();

    pinMode(PIN_RUN, OUTPUT);
    pinMode(PIN_PROG, INPUT | PULL_UP);
    pinMode(PIN_VBUS, INPUT_ANALOG); // GPIO_NC on the test board, must be ignored

    std::printf("rp2350-smoke: start\n");

    unsigned int counter = 0;
    while (true)
    {
        digitalWrite(PIN_RUN, counter & 1);
        digitalWrite(PIN_VBUS, true); // GPIO_NC on the test board, must be ignored

        noInterrupts();
        const bool inIsr = isInsideInterrupt();
        interrupts();

        // Read the pad level of the output back, some cycles after the write: the GPIO input of the SIO
        // passes the input synchroniser (2 cycles) and the pad
        const bool runLevel = digitalRead(PIN_RUN);

        std::printf("rp2350-smoke %u millis=%u prog=%d run=%d isr=%d\n", counter++, millis(), digitalRead(PIN_PROG),
                    runLevel, inIsr);
        delay(PRINT_INTERVAL_MS);
    }
}
