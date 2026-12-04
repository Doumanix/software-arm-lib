# rp2350-systemb-ets

SYSTEM B device (mask 07B0h) on the RP2350 (Pico 2 test board) for ETS download tests. The ETS loads the address
table, the association table, the group object table and the application program 1 (interface objects 1 to 4,
"ap1" and "par") of a small test application. The firmware uses the main() of the sblib, see `src/app_main.cpp`.

## Identity

The identity passed to `bcu.begin()` must match the ETS product. It is set with three CMake cache variables:

| Cache variable | Default | Meaning |
|---|---|---|
| `SYSTEMB_ETS_MANUFACTURER` | `0x004C` | Manufacturer ID |
| `SYSTEMB_ETS_DEVICE_TYPE` | `0xF7B0` | Device type (application number) |
| `SYSTEMB_ETS_APP_VERSION` | `1` | Application version |

The defaults match the test product `M-004C_A-F7B0-05-604E` (ETS objects `Number` 1 to 4 linked to the group
addresses 3/0/1 to 3/0/4; the firmware counts the objects from 0, so ETS object 1 is object 0 in the code). Another identity:

```
cmake --preset rp2350-pico2 -DSYSTEMB_ETS_MANUFACTURER=0x00FA -DSYSTEMB_ETS_DEVICE_TYPE=0x1234 \
      -DSYSTEMB_ETS_APP_VERSION=7
```

The values stay in the CMake cache until they are set again.

## Communication objects

Four objects of 1 bit, numbered from 0 like the application interface of the sblib:

| Object | Direction | Function |
|---|---|---|
| 0 | receive | value is sent on object 2 |
| 1 | receive | value is sent on object 3 |
| 2 | send | echo of object 0 |
| 3 | send | echo of object 1 |

## UART output

UART1, TX GPIO8, 115200 8N1. At every start (values as an example):

```
rp2350-systemb-ets: sblib <version>, mask 0x07b0, manufacturer 0x004c, device type 0xf7b0, version 1
physical address 15.15.255
load states 1-5: 0 0 0 0 0
```

Afterwards a line `physical address …` or `load states 1-5: …` whenever the physical address or one of the load
states of the interface objects 1 to 5 changes (0 unloaded, 1 loaded, 2 loading, 3 error), and one line per value
received on object 0 or 1, while the application runs:

```
object 0 = 1, sent on object 2
```

## Persistence

Like `rp2350-bcu-types`: a MemMapper in the persistent storage at the end of the flash
(`sblib/linker/rp2350_storage.ld`) in front of the last sector, which holds the UserEeprom, maps 0x300 bytes behind
the UserEeprom range.

## LEDs and button

PIN_RUN blinks slowly while the application runs (after an ETS download), fast otherwise. PIN_PROG is the
programming button and LED of the sblib.

## Build

```
cmake --preset rp2350-pico2
cmake --build --preset debug-rp2350-pico2
cmake --build --preset release-rp2350-pico2
```

`PICO_SDK_PATH` points to the Pico SDK 2.2.0, `ARM_TOOLCHAIN_PATH` or `MCUXPRESSO_TOOLCHAIN_PATH` to the
arm-none-eabi toolchain. The build writes ELF, BIN and HEX to `cmake-build/rp2350-pico2/<config>/`.

## Memory

`arm-none-eabi-size` (built with GNU 13.2.1, Pico SDK 2.2.0, default identity). The Pico SDK copies `.data` to RAM, it also
holds the code that runs from RAM; the Berkeley format counts it under `text`.

| Configuration | text | data | bss | BIN (flash) | RAM (`.ram_vector_table` + `.data` + `.bss`) |
|---|---|---|---|---|---|
| Debug | 130552 | 0 | 6704 | 126456 | 49148 |
| Release | 146008 | 0 | 6708 | 141912 | 55144 |

Heap and stack (2048 bytes each) are not included in the RAM column.
