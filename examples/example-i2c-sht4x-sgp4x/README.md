SHT4x and SGP4x measurement example (LPC1115 and RP2350)
========================================================

Reads a SHT4x (temperature, humidity) and a SGP4x (VOC/NOx) with the I2C master of the sblib (`I2cMaster`, 100 kHz)
and prints the same lines on both MCUs, so that the logs of one sensor board on both boards can be compared.
No KNX stack. The sensor drivers are `sblib/src/i2c/SHT4x.cpp` and `SGP4x.cpp` (SGP41 commands).

Wiring
------

| | LPC1115 | RP2350 (Pico 2, `SBLIB_BOARD pico2_testboard`) |
|---|---|---|
| I2C | `PIO0_4/SCL`, `PIO0_5/SDA` (I2C controller) | I2C0: `PIO_SDA` GPIO4, `PIO_SCL` GPIO5 (`gpio_rp2350_pico2_testboard.h`) |
| Pull-ups | external 3.3 kOhm on SCL and SDA | external 3.3 kOhm on SCL and SDA, the internal pulls are off |
| Output | sblib `serial`: TX `PIO1_7`, RX `PIO1_6` (SWD/JTAG connector) | UART1: TX GPIO8, RX GPIO9 (`PIN_TX`/`PIN_RX`) |

Both outputs: 115200 baud, 8N1. Sensors: SHT41 at 0x44, SGP40/SGP41 at 0x59, supply 3.3 V. The fault cases read from
0x30 (`FreeAddress` in `src/main.cpp`), which neither sensor nor a driver in `sblib/src/i2c` uses; change it if
another device on the bus uses 0x30.

Build
-----

```
cmake --workflow --preset build-arm-all           # LPC1115, Debug and Release
cmake --workflow --preset build-rp2350-pico2-all  # RP2350, Debug and Release
```

Toolchain from `ARM_TOOLCHAIN_PATH` (or `MCUXPRESSO_TOOLCHAIN_PATH`), the RP2350 build needs the Pico SDK 2.2.0 in
`PICO_SDK_PATH`. Images:

- LPC1115: `cmake-build/arm/<config>/example-i2c-sht4x-sgp4x_arm.bin` (and `.hex`, `.map`), from 0x0, flash up to
  0xF000. Start-up code, linker script and image check come from `sb_lpc11xx_firmware()` (`lpc11xx/`).
- RP2350: `cmake-build/rp2350-pico2/<config>/example-i2c-sht4x-sgp4x.bin` (and `.elf`)

Output
------

One line per event, `SBI2C <event>` followed by `key=value` pairs, separated by one space:

```
SBI2C start platform=LPC1115 version=1.0 i2c_hz=100000 core_hz=48000000
SBI2C sht4x_init result=ok
SBI2C sht4x_serial result=ok serial=0x0D2A3C4F
SBI2C sgp4x_init result=success
SBI2C sgp4x_feature_set result=success value=0x0240 type=SGP40
SBI2C sgp4x_self_test result=success
SBI2C sgp4x_serial result=success serial=0x000003A1B2C3
SBI2C fault case=address_nak addr=0x30 result=AddressNak expect=AddressNak pass=1
SBI2C fault case=address_nak_after_read write=Ok read=Ok result=AddressNak expect=AddressNak pass=1
SBI2C fault case=address_nak_busy write=Ok drain=Ok result=AddressNak expect=AddressNak pass=1
SBI2C fault case=data_nak_write_read result=skipped reason=no_trigger
SBI2C cycle n=1 ms=1532 sht=ok t=22.87 rh=41.06 raw_w=Ok raw_r=Ok crc=ok sgp=success comp=1 voc_raw=30412 nox_raw=15320 voc_index=0 nox_index=0 err_i2c=0 err_crc=0 err_drv=0
```

The values above are examples. `result` is `ok`/`fail` for the SHT4x driver, the name of the `SGP4xResult` for the
SGP4x driver and the name of the `I2cMasterResult` in the fault cases. `t` in degC and `rh` in %RH with two decimals,
`comp=1` if the SGP4x measurement uses them for its compensation (cropped to 0..100 %RH and -45..130 degC, the
printed values stay uncropped). The drivers retry a failed transfer, so each cycle
also measures the SHT4x directly with `I2cMaster` calls without retry: `raw_w` (command 0xFD), `raw_r` (read of
6 bytes 10 ms later, `none` without command), `crc` (`ok`/`fail` for both data words, `none` without data).
`err_i2c` (direct calls without `Ok`), `err_crc` (data words with a wrong CRC) and `err_drv` (failed driver calls of
the cycles) count since the start and are 0 on a good bus. `type` is `SGP40` for the feature set version 0x40
(`SGP4x.h`), otherwise `unknown`. The fault cases run once after the start; `pass=1` only if `result` is `expect`
and the other calls of the case (`write`, `read`, `drain`) returned `Ok`, so without a SHT4x both SHT4x cases give `pass=0`:

- `address_nak`: read from 0x30, an address without a slave on both boards
- `address_nak_after_read`: read of the SHT4x serial number, then at once a read from 0x30
- `address_nak_busy`: read from the SHT4x at once after its measurement command (the sensor does not acknowledge
  while it measures), `drain` is the read of the result 10 ms later
- `data_nak_write_read`: not run, neither sensor has a documented way to not acknowledge a written byte
