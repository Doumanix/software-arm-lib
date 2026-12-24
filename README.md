# software-arm-lib
Repository for the ARM library for NXP LPC1115 microcontroller.

## Build (LPC11xx)
Requirements: [CMake](https://cmake.org/download/) >= 3.28 and Git. Windows and Linux (x86_64) are supported.

Clone the repository and run in its root:
```
cmake -P script/build-lpc.cmake
# with an option, e.g. two parallel jobs
cmake -DSB_JOBS=2 -P script/build-lpc.cmake
```
Options (`-D<option>=<value>`) must be given before `-P`; options after `-P` are not seen by the script.
This builds the sblib, the bootloader, the bootloader updater and every example with the workflow preset
`build-arm-all` in Release and Debug, one project after the other; examples without CMake presets build in the IDE
only. An error stops the build and names the project and its log.

The script uses the first `arm-none-eabi-gcc` found in `-DARM_TOOLCHAIN_PATH=<dir>`, the environment variable
`ARM_TOOLCHAIN_PATH` or `PATH`, and Ninja from `-DNINJA=<path>` or `PATH`. If one of them is missing, it downloads
(versions as pinned in `script/tool-pins.txt`):
- Arm GNU Toolchain 14.2.rel1 from [Arm](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads)
  (`mingw-w64-x86_64` on Windows, `x86_64` on Linux)
- Ninja 1.12.1 from [ninja-build releases](https://github.com/ninja-build/ninja/releases/tag/v1.12.1)
  (`ninja-win.zip` on Windows, `ninja-linux.zip` on Linux)

Version, URL, file name and SHA-256 of each download are pinned in `script/tool-pins.txt`. The files are
extracted to `.toolchain/` in the checkout, nothing is installed elsewhere. `-DSB_NO_DOWNLOAD=ON` switches the
downloads off. macOS is not tested; pass your own toolchain there.

The images (`.bin`, `.hex`, ELF and map) are in `build-lpc/<project>/<Release|Debug>/`. At the end the script prints
size and SHA-256 of each image, the same table is in `build-lpc/build-lpc-summary.txt`. Another build folder can be set
with `-DSB_BUILD_DIR=<dir>`, the number of parallel jobs with `-DSB_JOBS=<n>`. Choose a build folder outside the
checkout or below `build-lpc/`; Git ignores only `build-lpc/`.

## Build (RP2350, in development)
The library is configured for the RP2350 with the CMake variable `SBLIB_MCU=RP2350` (default `LPC1115`). The
LPC11xx builds are not changed by it and do not need the Pico SDK.

Requirements: the [Pico SDK](https://github.com/raspberrypi/pico-sdk) exactly at tag `2.2.0` (commit
`a1438dff1d38bd9c65dbd693f0e5db4b9ae91779`, submodules are not needed) in `PICO_SDK_PATH`, or
`-DPICO_SDK_FETCH_FROM_GIT=ON` to fetch it; an Arm GNU Toolchain in `ARM_TOOLCHAIN_PATH` (or
`MCUXPRESSO_TOOLCHAIN_PATH`); picotool 2.2.0 in `PICOTOOL_DIR` (else the SDK builds it, which needs a host compiler).
The pin mapping comes from `SBLIB_BOARD` (`pico2_testboard`, or `custom` with `SBLIB_BOARD_HEADER`).

The example [rp2350-smoke](examples/rp2350-smoke) blinks the LED of a Pico 2, reads its level back and prints a
line on UART1 every 500 ms (counter, `millis()`, PROG button, LED level):
```
cd examples/rp2350-smoke
cmake --workflow --preset build-rp2350-pico2-all
```
The images are in `cmake-build/rp2350-pico2/<Release|Debug>/`.

## Unit tests of the sblib
For unit testing of the sblib, the following projects must be imported into the workspace and opened:  
- [lib-test-cases](test/lib-test-cases)  
- [sblib-test](test/sblib)  
- [sblib](sblib)  
- [Catch](Catch)

## Contributing

- Contributions are welcome!
- Please submit a pull request or open an issue for any bugs or feature requests.
- Please try to follow the existing code style and conventions when contributing.
- An MCUxpresso code style formatter can be found in the [software-arm-incubation](https://github.com/selfbus/software-arm-incubation/blob/main/mcuxpresso-code-style-formatter.xml)
  repository. It can be imported into the MCUxpresso IDE via:  
  `Window -> Preferences -> C/C++ -> Code Style -> Formatter -> Import...`.