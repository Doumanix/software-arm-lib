# CMSIS_CORE_LPC11xx for Cmake

## Overview

This project provides a CMake-based build system for the
ARM Cortex-M0 CMSIS core files targeting the NXP LPC1115 microcontroller.
It uses the ARM CMSIS 3.20 core headers (BSD-3-Clause style license) together with own LPC11xx
device headers written from the NXP user manual UM10398 (GPL-3, see License).

## Supported Architectures

The build supports multiple target architectures via the `CMSIS_ARCHITECTURE` cache variable:

| Architecture | Target Library           | Description                                                   |
|--------------|--------------------------|---------------------------------------------------------------|
| `arm`        | `CMSIS_CORE_LPC11xx_arm` | Cross-compilation for ARM Cortex-M0 (requires toolchain file) |
| `x86`        | `CMSIS_CORE_LPC11xx_x86` | Native 32-bit build for testing/emulation                     |
| `x64`        | `CMSIS_CORE_LPC11xx_x64` | Native 64-bit build for testing/emulation                     |

The x86/x64 builds define `IAP_EMULATION` for use in host-based unit testing.

## Requirements

- [CMake](https://cmake.org/download/) >= 3.28
- [Ninja](https://ninja-build.org/) (Multi-Config generator)
- For ARM builds: an `arm-none-eabi` toolchain, reference is the
  [Arm GNU Toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) 14.2.rel1
  (`ARM_TOOLCHAIN_PATH` or `PATH`, see `cmake/toolchains/arm-none-eabi.cmake`; the toolchain of MCUXpresso works too)

## Building with Presets

```bash
# ARM target (Debug + Release)
cmake --workflow --preset build-arm-all

# x64 target (Debug + Release)
cmake --workflow --preset build-x64-all

# x86 target (Debug + Release)
cmake --workflow --preset build-x86-all
```

Or configure and build individually:

```bash
cmake --preset arm
cmake --build --preset debug-arm
```

## License

The ARM CMSIS core headers carry a BSD-3-Clause style license in their file headers
("Copyright (c) 2009 - 2013 ARM LIMITED. All rights reserved. Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met: ..."):

- [inc/core_cm0.h](inc/core_cm0.h)
- [inc/core_cmFunc.h](inc/core_cmFunc.h)
- [inc/core_cmInstr.h](inc/core_cmInstr.h)

See these headers for the full license terms.

The device headers are own text under the GNU General Public License version 3, written from the
NXP user manual UM10398 "LPC111x/LPC11Cxx User manual" (Rev. 12.4, 22 December 2016):

- [inc/LPC11xx.h](inc/LPC11xx.h)
- [inc/lpc11xx_registers.h](inc/lpc11xx_registers.h)

The ARM CMSIS core headers above keep their BSD-3-Clause style license.

## Inspired and adapted from
mariosk8s´s https://github.com/mariosk8s/CMSIS_CORE_LPC11xx
