# Hardware abstraction of the sblib: LPC11xx and RP2350

Description of the current state. The sblib was written for the NXP LPC11xx; the RP2350 port
keeps the LPC11xx interfaces and provides a second implementation behind them. This document
does not describe a planned restructuring.

## Platform and board selection

| Item | LPC11xx | RP2350 |
|---|---|---|
| Platform macro (`sblib/platform_detect.h`) | `SBLIB_PLATFORM_LPC11XX`, from compiler definition `__LPC11XX__` (also used for host builds with CPU emulation) | `SBLIB_PLATFORM_RP2350`, from `PICO_RP2350` set by the Pico SDK |
| CMake target | `sblib_arm`, `sblib_x86`, `sblib_x64` | `sblib_rp2350` |
| Source list (`sblib/sblib.cmake`) | `SBLIB_SRC` | `SBLIB_RP2350_SRC`: `SBLIB_SRC` plus the platform files, minus the excluded files |
| Pin names (`sblib/io_pin_names.h`) | `hardware/gpio_lpc11xx.h` (`_gnax` or `_fused_io` selected by macro) | `hardware/gpio_rp2350_pico2_testboard.h`, or the header named by `SBLIB_BOARD_HEADER` |
| Register access (`sblib/platform.h`) | CMSIS `LPC11xx.h` | Pico SDK headers only (`hardware/gpio.h`, `irq.h`, `sync.h`) |

## Shared code

Compiled for both platforms:

- the KNX stack in `sblib/inc/sblib/eib/` and `sblib/src/eib/` (BCU types, telegram layers, address
  and communication object tables, properties, `bus.cpp`, `UserEeprom`, hardware descriptor),
- `mem_mapper.cpp` and the platform independent helpers of `SBLIB_CORE_SRC` (`debounce`,
  `ring_buffer`, `print`, `stream`, `utils`, ...),
- the public interfaces `digital_pin.h`, `timer.h`, `interrupt.h`, `internal/iap.h`, `platform.h`.

Platform branches in this code (`SBLIB_PLATFORM_RP2350`): the public interfaces declare the RP2350 implementation
next to the LPC11xx one; `bcu_base.cpp` waits for the programming pin to settle, `internal/bootloader_commands.cpp`
hands nothing over to a bootloader (there is none for the RP2350), `mem_mapper.h` uses wide allocation-table entries,
`userEepromFlash.h` stops the build with `#error` (use `UserEepromStore`) and `eepromPageStore.h` the build for
the LPC11xx (it keeps `UserEepromFlash`), `main.cpp` sets up the library, `utils.cpp` blinks a fatal error.
`bus.cpp` has no platform branch.

## Interfaces with one implementation per platform

| Interface (shared header) | LPC11xx implementation | RP2350 implementation |
|---|---|---|
| Digital pins (`digital_pin.h`, `ioports.h`) | `src/lpc11xx/digital_pin.cpp`, `digital_pin_port.cpp`, `digital_pin_pulse.cpp` | `src/rp2350/digital_pin.cpp` |
| Timers (`timer.h`, class `Timer`) | `src/timer.cpp` (hardware timers) | `src/rp2350/timer.cpp` (emulation on the 1 MHz system timer), `timer_pio_tx.cpp` and `timer_pio_rx.cpp` (PIO and DMA for the bus) |
| Time (`millis()`, `delay()`, `delayMicroseconds()`) | `src/timer.cpp` (SysTick) | `src/rp2350/time.cpp` (64 bit counter of TIMER0, no interrupt) |
| Flash programming (`internal/iap.h`) | `src/iap.cpp` (IAP ROM calls) | `src/rp2350/iap.cpp` (Pico SDK flash functions, storage boundary checks) |
| Platform services (`platform.h`: `NVIC_SystemReset()`, `SystemCoreClock`; RP2350 only: `hwRandom()`) | CMSIS (`vendor/CMSIS_CORE_LPC11xx`) | `src/rp2350/platform.cpp` (watchdog reboot, `hwRandom()` with `get_rand_32()`) |
| Startup and linker script | own start-up code and linker script parts in `lpc11xx/` (see `lpc11xx/README.md`), used by the application | Pico SDK runtime plus `linker/rp2350_storage.ld` |

On the RP2350 the pin modes of the LPC11xx (`PULL_UP`, `PULL_DOWN`, `REPEATER_MODE`,
`OUTPUT_MATCH`, ...) are mapped to the RP2350 pad configuration. `HYSTERESIS` is ignored.
`OPEN_DRAIN` is emulated, the GPIO has no open-drain mode: the output latch stays 0 and the logical
value switches the output enable (1 = released, 0 = low), with `digitalWrite()`, `portWriteMask()`,
`pinDirection()` and `portDirection()` as on the LPC11xx; a `pinMode()` without `OPEN_DRAIN` ends it
(`src/rp2350/digital_pin.cpp`). A `digitalWrite()` of an open-drain pin is a function call instead
of a single SIO write. `OUTPUT_MATCH` is emulated
by the `Timer` class, only on `PIN_EIB_TX`, and `INPUT_CAPTURE` only on the bus input `PIN_EIB_RX`; on other pins
they give a normal output or input (the timer calls of the application stop with `fatalError()`, see `timer.h`).

## Not available on the RP2350 yet

`SBLIB_RP2350_EXCLUDED_SRC` removes the ADC (`analog_pin.cpp`), SPI, serial (`serial.cpp`,
`serial0.cpp`, `soft_uart.cpp`) and the `graphical_eadogs` LCD driver from the RP2350 library.
It also leaves out the user EEPROM backends `UserEepromSpi` (`spi_eeprom.cpp`, `userEepromSpi.cpp`:
there is no RP2350 SPI driver) and `UserEepromFlash` (`userEepromFlash.cpp`: `iapErasePage()` in
`rp2350/iap.cpp` erases the whole sector and programs the other pages back with interrupts enabled
in between); an application choosing `UserEepromSpi` fails to link, one including
`userEepromFlash.h` fails to compile (`#error`). See the user EEPROM section of [README.md](README.md).
Applications must not use them there; application code that needs them is guarded by
`SBLIB_PLATFORM_RP2350` or `SBLIB_PLATFORM_LPC11XX`.

The I2C sensor drivers (`src/i2c/*`) are part of the RP2350 library and use the I2C master
below. `SHT1x` drives its pins directly: its data pin uses the emulated `OPEN_DRAIN`. Between its
clock and data edges it waits with `pinEdgePause()` and `pinEdgePauseFastCpu()` (`digital_pin.h`):
one NOP and nothing on the LPC11xx, at least 1 us on the RP2350. The clock pulses of `shiftOut()` and
`shiftIn()` (`src/digital_pin_shift.cpp`) have no such pause and depend on the CPU clock.

## I2C master

The I2C master (`sblib/inc/sblib/i2c_master.h`) is in the RP2350 library. The parameter checks and
the error handling of the `...WithRetry()` functions are shared (`src/i2c_master.cpp`); the
transport of the RP2350 is `src/rp2350/i2c_master.cpp` with `hardware_i2c` of the Pico SDK
(polling, no interrupt, no DMA). Instance and pins come from `PIO_SDA` and `PIO_SCL` of the board
header (GPIO 4n/4n+1: I2C0, 4n+2/4n+3: I2C1); the internal pulls are off, the bus needs external
pull-ups. The instance and the bit rate are file-wide in the transport: there is only the object
`i2cMaster`, a second `I2cMaster` object would share the controller with it. Differences to the
LPC11xx: no forced access, `ArbitrationLost` is reported as `AddressNak` (the SDK cannot tell them
apart), `recoverBus()` returns Ok only if SDA is high after its STOP (the LPC11xx transport reads
SDA before the STOP only). The comment at the top of `src/rp2350/i2c_master.cpp` lists the results
of the SDK and the result each one gives, and the behaviour with a held SDA that is taken from the
SDK and not shown on the device. An application that does not use the I2C master does not get it
linked.

## Application side

Applications keep one source tree and select per platform with the platform and board macros,
for example the output pin table and the GPIO access of the out8-bcu1 application. Pin
numbers come from the board header (`PIN_EIB_TX`, `PIN_EIB_RX`, `PIN_PROG`, `PIN_RUN`, ...) or
from the application's own tables.
