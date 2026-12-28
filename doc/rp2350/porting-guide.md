# Porting an LPC11xx application to the RP2350

Step by step, using the out8-bcu1 application (variants `o8_pico2tb_*`, Pico 2 test board) as the
example. Read [README.md](README.md) first for the build requirements and
[hardware-abstraction.md](hardware-abstraction.md) for what is shared between the platforms.

Reference material in this repository:

| Example | Shows |
|---|---|
| `examples/rp2350-smoke` | Minimal build and board check: LED, UART, timer interrupt, flash erase/program |
| `examples/rp2350-knx-bcu1` | Complete BCU1 device with the sblib `main()`, as an application would use it |
| `examples/rp2350-bcu-types` | Link check of BCU2, MASK0701, MASK0705 and SYSTEMB |

## 1. Keep one source tree

Port the application in place instead of copying it. Platform differences go behind
`SBLIB_PLATFORM_RP2350` / `SBLIB_PLATFORM_LPC11XX` (from `sblib/platform_detect.h`) and, for pin
tables, behind the board macro `SBLIB_BOARD_RP2350_PICO2_TESTBOARD`. In out8-bcu1 only three
places differ: the output pin table (`inc/config.h`), the GPIO access (`inc/outputs.h`) and the
random start delay (`src/app_out8.cpp`).

## 2. CMake: a separate RP2350 build file

Select the platform in the application's `CMakeLists.txt` and hand over to a second file, as
out8-bcu1 does:

```
set(SBLIB_MCU "LPC1115" CACHE STRING "Target microcontroller (LPC1115, RP2350)")
if(SBLIB_MCU STREQUAL "RP2350")
    include(${CMAKE_CURRENT_LIST_DIR}/out8-bcu1-rp2350.cmake)
    return()
endif()
```

The RP2350 file (`out8-bcu1-rp2350.cmake`) does, in this order:

1. include `<sblib>/cmake/rp2350/pico_sdk_setup.cmake` **before** `project()`,
2. `project(<name> LANGUAGES C CXX ASM ...)`, then `pico_sdk_init()`,
3. `add_subdirectory(<sblib>/sblib sblib)`, which defines `sblib_rp2350`,
4. reuse the source list of the LPC build and remove the LPC-only files (the LPC startup code and
   sources that use the LPC11xx ADC),
5. `add_executable(...)` and `target_link_libraries(... pico_stdlib sblib_rp2350)`,
6. turn stdio off if the UART pins are used otherwise (`pico_enable_stdio_uart(<target> 0)`),
7. post-build: `size`, and `objcopy` to `.hex` and `.bin`.

The Pico SDK toolchain does not set `CMAKE_SIZE`; the examples look for `arm-none-eabi-size` next
to the compiler. Define the build variants as a list of name and defines (out8-bcu1:
`o8_pico2tb_bi` with `BI_STABLE`, `o8_pico2tb_mono` with `OUT8_RP_MONOSTABLE`) and add one
executable per entry.

## 3. Presets

Add a configure preset `rp2350-pico2` next to the LPC presets. The variables are the same in
the sblib, the examples and out8-bcu1:

```
"SBLIB_MCU": "RP2350",
"SBLIB_BOARD": "pico2_testboard",
"PICO_PLATFORM": "rp2350-arm-s",
"PICO_BOARD": "pico2",
"PICO_SDK_PATH": "$env{PICO_SDK_PATH}"
```

Add the build presets `debug-rp2350-pico2` and `release-rp2350-pico2` (and a workflow if you
want both). Set `PICO_SDK_PATH`, `ARM_TOOLCHAIN_PATH` (or `MCUXPRESSO_TOOLCHAIN_PATH`) and
`PICOTOOL_DIR` in the environment.

## 4. `config.h` and the board header

- The sblib pin names (`PIN_EIB_TX`, `PIN_EIB_RX`, `PIN_PROG`, `PIN_RUN`, ...) come from the board
  header selected by `SBLIB_BOARD` (`sblib/inc/sblib/hardware/gpio_rp2350_pico2_testboard.h`). For
  your own hardware use `SBLIB_BOARD=custom` with `SBLIB_BOARD_HEADER=<file>`.
- An own board header must define the I2C pins `PIO_SDA` and `PIO_SCL`, also if the board has no
  I2C: the library always builds `src/rp2350/i2c_master.cpp`, which stops with `#error` without
  them. SDA must be an even GPIO and SCL an odd GPIO of the same I2C instance (GPIO 4n/4n+1: I2C0,
  4n+2/4n+3: I2C1), checked by `static_assert`.
- `GPIO0` cannot be the programming pin: `BcuBase` treats the pin value 0 as "no programming pin".
- Pins reserved by the Pico 2 itself (GPIO23, 24, 25, 29) and the pins the board header already
  uses are not free. Free on the test board: GPIO2, 3, 6, 7, 10 to 21 and 26.
- Application pin tables are guarded by the board macro. out8-bcu1 uses an eight-channel table
  for the bi-stable variant (ON pins GPIO2, 3, 6, 7, 10 to 13; OFF pins GPIO14 to 21) and
  produces `#error` for RP2350 boards without a table, so a new board cannot silently use the
  wrong pins.
- Options the RP2350 does not support yet must fail at compile time (out8-bcu1 rejects
  `HAND_ACTUATION`, `BUSFAIL` and `ZERO_DETECT` on the Pico 2 test board).

## 5. Code changes

- **GPIO access:** use the portable sblib functions (`pinMode()`, `digitalWrite()`,
  `portWriteMask()`). `LPC_GPIO` and `gpioPorts[]` exist only on the LPC11xx. On the RP2350
  `portWriteMask(0, mask, value)` addresses GPIO0 to 31 and port 1 GPIO32 to 47.
- **Drivers not ported:** ADC, SPI and serial are not in the RP2350 library, nor are the SPI
  EEPROM driver with `UserEepromSpi` (no RP2350 SPI driver) and `UserEepromFlash` (`iapErasePage()`
  erases the whole sector there); the I2C master
  (`i2c_master.h`) and the I2C sensor drivers (`src/i2c/*`) are. Replace the use
  (out8-bcu1 does not read an ADC pin for its random start delay; it uses `hwRandom()`), or
  exclude the file in the RP2350 build as out8-bcu1 does for its bus voltage code.
- **Startup:** do not link the LPC startup code or linker script. The Pico SDK runtime and the
  sblib `main()` are used; the sblib adds the storage region to the linker script.
- **Flash and RAM:** flash layout is not hard coded. Persistent data goes through `UserEeprom` and
  `MemMapper` in the storage area at the end of the flash (`SBLIB_RP2350_STORAGE_SIZE`).
  Unlike on the LPC11xx (up to `0xFFFF`), the virtual addresses of `MemMapper` end at `0x7FFF`
  because its allocation table holds 128 two byte entries; `addRange()` behind it returns
  `Error::InvalidAddress`.

## 6. Pitfalls

**Internal pull-downs (RP2350-E9).** The RP2350 A2 has a silicon erratum (E9, RP2350 datasheet
Appendix D.5.1, fixed in A3 according to Appendix C.2.1) that makes the internal pull-down unreliable on an
input. Do not rely on a floating input or an internal pull-down to read a defined low level or to gather entropy: the
out8-bcu1 comment in `inc/config.h` replaces the floating-ADC-pin trick with `hwRandom()` for
this reason. Where an input needs a defined level, use an external resistor; see the datasheet
for the values.

**Flash pauses.** The flash cannot be read while it is erased or programmed. `iap.cpp` disables
interrupts around each flash operation and the Pico SDK flash functions run from RAM. A
program cycle therefore stops the bus ISR for its duration. A sector erase took 37.9 to 39.4 ms on the test board;
a telegram arriving during an erase is lost and not acknowledged, so the sender repeats it. Sectors are erased only when
persistent data is written, for example by the commit of `EepromPageStore`. `BcuDefault::flushUserMemory()` calls
`Bus::pause()` before `UserEeprom::writeUserEeprom()` so that no telegram is cut in half. A pause
can lose a telegram if it cuts its first transmission and all repetitions: by default three
(KNX 03_05_01 4.3.3), each at least 50 bit times after the end of the frame (03_02_02 2.3.1). A frame of
n octets lasts 13 n - 2 bit times, and after `resume()` the library waits 42 bit times of line idle before it
receives (`Bus::initState()`), so the loss starts at a pause of 2 (13 n - 2) + 3 x 50 - 42 bit times: 32.5 ms
for the shortest frame (8 octets), 73.1 ms for the longest standard frame (23 octets). Keep flash writes short
and do not start your own long flash operations from the application.

**Interrupt code in RAM.** Code that runs in the bus-timing path must not be fetched from flash,
otherwise a cache miss changes the pulse timing. The sblib timer emulation uses
`__not_in_flash_func` (macro `TIMER_RAM_FUNC` in `src/rp2350/timer_emulation.h`) and takes its alarm
interrupts directly from the vector table in RAM. Application interrupt handlers that are
time critical should be placed the same way. The whole bus interrupt path (`alarmIrq`, `pioRxIrq`
and everything they call: bus state machine in `bus.cpp`, timer emulation in `timer.cpp`,
`timer_pio_tx.cpp` and `timer_pio_rx.cpp`, `millis()`, the bus callbacks of the BCU, user
RAM/EEPROM, memory and address table access, the error path) is placed in RAM by the linker script `sblib/linker/rp2350/memmap_default.ld`,
which `cmake/rp2350/pico_sdk_setup.cmake` selects through `PICO_LINKER_SCRIPT_PATH` unless the
application sets it. The script is the SDK memory map with additional object files in the
`EXCLUDE_FILE` lists of `.text` and `.rodata`; their code and constants are copied to RAM by crt0. The sblib is
compiled with `-ffunction-sections -fdata-sections` (unless `PICO_NO_GC_SECTIONS` is set), so the linker drops the
unused functions and constants of these objects instead of copying them as well.
Code outside this path (for example `Bus::pause()` callers in the application) still runs from
flash. Host tests with slow interrupt handlers cover the timing.
After linking, every build with this memory map checks this list (`cmake/rp2350/sblib_ram_check.cmake`, hooked in by
`pico_sdk_setup.cmake`; builds that run entirely from RAM, `no_flash` and `copy_to_ram`, are not checked): the build
fails if a function reached by direct calls from `alarmIrq`, `pioRxIrq`, the bus handler (`TIMER16_1_IRQHandler`,
`Bus::timerInterruptHandler`) or the functions that the bus interrupt calls virtually lies in flash, and names the
function, its caller and the source file whose object belongs into both lists. These virtual calls are the
implementations of the bus callbacks (`finishedSendingTelegram()`, `getLayerStatus()` of `CallbackBus`) and of the
address table (`indexOfAddr()`, `tableLength()` and `readAddrTable()` of `AddrTables`), the calls behind
`readAddrTable()` (`readBlock()` of `UserEeprom`, `UserEepromBCU2` and `UserRam`, `Memory::inRange()`, `addrTabAddr()`
of `UserEepromBCU2` and `UserEepromSYSTEMB`, `UserRamBCU1::statusOffset()`) and `BcuDefault::layerStatus()` and
`BcuBase::send()`. The build also fails if a program with the bus lacks one of the fixed entries or if one of these
patterns matches no function (a renamed function or a changed signature would leave its path unchecked); the pattern
of `addrTabAddr()` must match only in a program with `UserEepromBCU2` (every BCU2, mask and SYSTEMB), the BCU1 has
none. It also fails if the `EXCLUDE_FILE` lists of `.text` and `.rodata` differ. Other indirect calls (virtual
functions, function pointers) are not followed, and interrupt handlers of the application are not checked; an
application that needs one in RAM places it there with `__not_in_flash_func`. The check covers only the objects of
the list reached this way: objects that the interrupt reaches only through further indirect calls or not at all keep
their place in the list without a check, so a passing check does not prove the list complete. Not checked, and in
flash: behind `readAddrTable()` of the BCU2 and the masks derived from it, `BCU2::readUserMemory()` calls the memory
extension (`UserMemoryExtension`) and the `MemMapper` if the table address lies outside of the user EEPROM and the
user RAM, and the user EEPROM calls its backend (`UserEepromStore` with `EepromPageStore` etc.) if one is set. These
run in the interrupt only then and read from the XIP. After a failed check the ELF, BIN and HEX files of the program
stay in the build directory; they must not be flashed.

**Pin function of the TX pin.** The `OUTPUT_MATCH` pin mode of `PIN_EIB_TX` selects the PIO
function. Do not configure `PIN_EIB_TX` or `PIN_EIB_RX` in the application.

**Open drain outputs** do not exist in the RP2350 GPIO. `OPEN_DRAIN` is emulated in `digital_pin.cpp` (output
latch 0, the value switches the output enable), see [hardware-abstraction.md](hardware-abstraction.md). The LPC
workaround for `PIO0_5` in the out8-bcu1 pin table is not needed there.

**No sleep in `waitForInterrupt()`.** On the RP2350 it is a NOP (`interrupt.h`): there is no periodic interrupt like
the SysTick of the LPC11xx, so a WFI could sleep until the next bus edge. Wait loops of the library and of the
application run at full load. `Bus::pause()` sleeps with `waitForInterruptMasked()`.

**No bootloader.** There is no Selfbus bootloader for the RP2350. A restart into the bootloader (A_Restart Master
Reset with Erase Code 07h and Channel Number FFh) is answered like any other Master Reset, with Error Code 02h or 03h,
and does not restart the device (`checkApciForMagicWord()` in `src/internal/bootloader_commands.cpp`).

**Bus power-fail detection** (`BUSFAIL`, ADC based) is not available.

**Differences from the LPC11xx** of the emulated timers (`src/rp2350/timer.cpp`):

- The timers count microseconds only. `prescaler()` accepts only the value for 1 MHz
  (`SystemCoreClock / 1000000 - 1`, as the bus sets it); any other value, as well as
  `counterMode()` or `matchModePinConfig()` other than `DISABLE`, calls `fatalError()`.
  Convert the match values of the application to microseconds instead. Without a call of
  `prescaler()` an LPC11xx timer counts at the system clock (prescale register 0 after reset), the
  emulated timer in microseconds.
- Match pins, PWM and capture exist only for the bus. `matchMode()` with `CLEAR`, `SET` or
  `TOGGLE`, `pwmEnable()` on a channel other than `MAT0` of the bus timer and `captureMode()`
  with `RISING_EDGE`, or with `FALLING_EDGE` on a channel other than `CAP0` of the bus timer,
  call `fatalError()`. `captureMode()` with `DISABLE` or `INTERRUPT` alone is accepted on every
  channel, as it captures nothing on the LPC11xx either. An application that drives a pin by a
  timer (PWM of a dimmer, LED or relay) needs its own RP2350 implementation.
- At most three timers can be begun at the same time: each takes one of the four alarms of TIMER0,
  and the default alarm pool of `pico_time` holds the fourth (a fourth `begin()` panics with
  "No alarms available").
- A match value that the counter has already passed fires at once. The LPC11xx fires it only
  after the counter wrapped and reached the value again.

## 7. Tests

1. Build the library tests and the RP2350 host tests (`test/lib-test-cases`, `test/rp2350-host`,
   see [README.md](README.md)); both run on the development host without hardware.
2. Build every RP2350 variant of your application in Release and Debug. Add an example-style
   link check if you add a new BCU type.
3. Add application tests that run against the LPC emulation on the host, as for the LPC build.
4. Only then flash a test board and compare the bus behaviour with the LPC11xx device, see
   [tp1-timing.md](tp1-timing.md) for how the timing of a test board was measured.
