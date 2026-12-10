# RP2350 / RP2354 support of the sblib

Overview of the RP2350 port: what is supported, how it is selected and built, and where the
details are documented. The sblib is licensed under the GPL version 3 (see `LICENSE` in the
repository root); components of the Pico SDK are covered in
[third-party-notices.md](third-party-notices.md).

| Document | Content |
|---|---|
| [porting-guide.md](porting-guide.md) | Step by step: bring an LPC11xx application to the RP2350 |
| [hardware-abstraction.md](hardware-abstraction.md) | Which headers are shared, which implementation exists per platform |
| [tp1-timing.md](tp1-timing.md) | Measured TP1 bus timing on the test board |
| [third-party-notices.md](third-party-notices.md) | Pico SDK and picotool licenses, distribution of binaries |

## Scope

The RP2350 build contains the complete KNX stack (BCU1, BCU2, MASK0701, MASK0705, SYSTEMB), the
bus timer emulation, the persistent storage, the digital pin functions, the I2C master
(`i2c_master.h`, see [hardware-abstraction.md](hardware-abstraction.md)) and the I2C sensor
drivers (`src/i2c/*`). Not ported yet are the ADC, SPI and serial drivers and the driver of the SPI
memory chips of the 25xx family (`spi_eeprom.cpp`) with the user EEPROM backend `UserEepromSpi`;
they are listed in `SBLIB_RP2350_EXCLUDED_SRC` in `sblib/sblib.cmake`. The user EEPROM backend
`UserEepromFlash` is left out on purpose, see [User EEPROM on the RP2350](#user-eeprom-on-the-rp2350).

## Differences from the LPC11xx

Details in [porting-guide.md](porting-guide.md), sections 5 and 6:

- `waitForInterrupt()` does not sleep, it is a NOP (`interrupt.h`); wait loops run at full load.
- The virtual addresses of `MemMapper` end at `0x7FFF` (LPC11xx: `0xFFFF`).
- There is no bootloader: a restart into the bootloader is answered as an unsupported Master Reset and does not
  restart the device.
- The timers count microseconds: `prescaler()` accepts only the value for 1 MHz, else `fatalError()`.
- A match value the counter has already passed fires at once, not after the wrap (`matchDelay()` in
  `src/rp2350/timer.cpp`).

## Selecting the platform

| CMake variable | Values | Meaning |
|---|---|---|
| `SBLIB_MCU` | `LPC1115` (default), `RP2350` | Target microcontroller. `RP2350` builds the library target `sblib_rp2350` against the Pico SDK; the LPC1115 targets are not created. |
| `SBLIB_BOARD` | `pico2_testboard` (default), `custom` | Pin mapping. `custom` needs `SBLIB_BOARD_HEADER`, the file name of an own board header found via the include path. |
| `PICO_PLATFORM` | `rp2350-arm-s` (default) | Cortex-M33, secure. |
| `PICO_BOARD` | `pico2` | Pico SDK board (flash size, clocks). Expected for `pico2_testboard`. |
| `SBLIB_RP2350_STORAGE_SIZE` | `32768` (default) | Size of the persistent storage at the end of the flash in bytes, multiple of 4096. The last 5 sectors are the region of the `EepromPageStore`, the rest (3 sectors in the default) is free for a `MemMapper`. Below 20480 bytes the configuration fails (the number of sectors comes from `EepromStoreRegion::Rp2350Units`); an existing build directory with a smaller value in its CMake cache has to be configured anew. |

In C++ code the platform is detected by `sblib/platform_detect.h`, which defines exactly one of
`SBLIB_PLATFORM_LPC11XX` and `SBLIB_PLATFORM_RP2350`. The board defines
`SBLIB_BOARD_RP2350_PICO2_TESTBOARD` (or the header named by `SBLIB_BOARD_HEADER`).

## Build

Requirements: CMake 3.28 or newer, Ninja, an arm-none-eabi GCC (the same toolchain can build
LPC1115 and RP2350), the external Pico SDK **2.2.0** and picotool **2.2.0** (the Pico SDK 2.2.0 accepts 2.1.1 or newer).

| Environment variable | Used for |
|---|---|
| `PICO_SDK_PATH` | Pico SDK 2.2.0 checkout (CMake variable or environment; the SDK import file can fetch release 2.2.0 if none is given) |
| `ARM_TOOLCHAIN_PATH` or `MCUXPRESSO_TOOLCHAIN_PATH` | arm-none-eabi toolchain directory, becomes `PICO_TOOLCHAIN_PATH` |
| `PICOTOOL_DIR` | Directory with `picotoolConfig.cmake`; without it the SDK tries to build picotool from source |

An application includes `cmake/rp2350/pico_sdk_setup.cmake` **before** its `project()` call, calls
`pico_sdk_init()` after it, adds the `sblib` directory and links `sblib_rp2350` together with
`pico_stdlib`. The presets named `rp2350-pico2` (in `sblib/`, in the examples and in the
applications) set the variables of the table above. Example:

```
cmake --preset rp2350-pico2
cmake --build --preset release-rp2350-pico2
```

Minimal examples: `examples/rp2350-smoke` (board check, timer, flash), `examples/rp2350-knx-bcu1`
(complete BCU1 device), `examples/rp2350-bcu-types` (link check of BCU2, MASK0701, MASK0705 and
SYSTEMB).

## KNX bus by PIO

The bus code (`sblib/src/eib/bus.cpp`) is shared with the LPC11xx and uses the LPC11xx timer
interface. On the RP2350 the timer emulation emulates that interface from the 1 MHz system timer,
in three files under `sblib/src/rp2350/`:

- `timer.cpp`: the `Timer` class, match processing in the alarm interrupt of each timer.
- `timer_pio_tx.cpp`: the TX pulses of the bus timer. A PIO state machine switches the TX pin at
  the planned edge times, independent of the interrupts.
- `timer_pio_rx.cpp`: the capture of the RX edges. A PIO state machine detects the falling edges
  of the RX pin and DMA copies the system time of each edge, so the capture value does not depend
  on the interrupt latency.

The bus interrupt path runs from RAM (`sblib/linker/rp2350/memmap_default.ld`, see the porting
guide, "Interrupt code in RAM").

Time critical interrupt code of the timer emulation runs from RAM. Measured timing is in
[tp1-timing.md](tp1-timing.md).

## Storage

`sblib/linker/rp2350_storage.ld` reserves the last `SBLIB_RP2350_STORAGE_SIZE` bytes of the flash.
The link fails if the firmware reaches into that area. The area holds `UserEeprom` (last sector) and
the `MemMapper` region; the last five sectors (`eepromStoreRegion()`, `sblib/eib/eepromStoreRegion.h`) are the
region of the `EepromPageStore`, whose last sector is the one of the legacy `UserEeprom`.
`sblib/src/rp2350/iap.cpp` implements the LPC11xx IAP interface on the Pico SDK flash functions and
erases or programs only inside this area. The flash geometry is
4 KiB sectors and 256 byte pages. Because the managed region lies at the end of a flash with more
than 256 pages, a `MemMapper` allocation table entry is wider than one byte there (see
`mem_mapper.h`).

## User EEPROM on the RP2350

The application chooses where the user EEPROM is kept when it creates the BCU, at runtime; there is
no build option. Without a backend the user EEPROM is a RAM mirror, saved in the last flash sector
(default of all BCU types). `MASK0701` takes a `UserEepromBackend` in its constructor:

```
UserEepromStore userEepromStore(UserEepromMASK0701::SIZE, FLASH_SECTOR_SIZE);
MASK0701 bcu = MASK0701(&userEepromStore);
```

| Way | On the RP2350 | Power loss |
|---|---|---|
| RAM mirror (default) | yes | The mirror is written to a page of the last sector; when it starts again at the first page, the sector is erased first. With MASK0701 the page is the whole sector, so every save erases it. A power loss while the sector is erased loses the whole user EEPROM. |
| `UserEepromStore` | yes, recommended | The `EepromPageStore` in the region of `eepromStoreRegion()` (last 5 sectors of the storage, one sector of 4 KiB in RAM). A commit never erases or programs the current directory and the sectors it maps, so after a power loss every logical page reads its old or its new content. Changes not committed yet are lost. On the first start the store takes over the RAM mirror from the last sector (second argument), so the ETS programming is kept. |
| `UserEepromSpi` | no | The SPI EEPROM driver uses the SSP port of the LPC11xx, there is no RP2350 SPI driver. |
| `UserEepromFlash` | no | `iapErasePage()` erases the whole sector and programs the other pages back with interrupts enabled in between, a power loss in between loses them. `userEepromFlash.h` stops the compilation on the RP2350 with an `#error`. |

`examples/rp2350-bcu-types` builds `rp2350-bcu-mask0701-store`, a MASK0701 with `UserEepromStore`.

## Tests and CI

- `test/rp2350-host`: unit tests of the RP2350 sources on the development host against a small
  simulation of the Pico SDK (IAP, pins, timer emulation, the library code of `src/eib/bus.cpp` on a simulated
  bus line). Run with `cmake --workflow --preset host-test`. Details: `test/rp2350-host/README.md`.
- `test/lib-test-cases`: the library test cases (x64 host build).
- `.github/workflows/rp235x-ci.yml`: builds and runs the host tests, builds the RP2350 examples
  and the RP2350 variants of the out8-bcu1 application (Arm GNU Toolchain 13.2.rel1, Pico SDK
  2.2.0, picotool 2.2.0).
