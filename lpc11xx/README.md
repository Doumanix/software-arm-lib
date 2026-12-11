# LPC11xx start-up code and build parts

Own start-up code, C library hooks and linker parts for LPC1115 firmware, used instead of the NXP start-up code
and the NXP run-time library. The directory is outside `sblib/` and outside every `src/`, so the MCUXpresso
project `sblib` does not compile it; each app project links it as `src/lpc11xx` or through CMake.

| File | Content |
|---|---|
| `startup_lpc11xx.cpp` | vector table, reset handler, default handlers |
| `libc_stubs.cpp` | `_sbrk()` (heap up to the stack reserve) and `abort()` (`fatalError()`) for newlib-nano |
| `lpc11xx_app_sections.ld` | sections of the linker script, included by the CMake and the MCUXpresso linker scripts |
| `lpc11xx_app.ld.in` | CMake template of the linker script (`MEMORY`, memory symbols, `__StackSize`) |
| `lpc11xx_firmware.cmake` | `sb_lpc11xx_firmware()`, `sb_lpc11xx_add_app_variant()` and helpers for the CMake build of apps |
| `check_lpc_image.cmake` | post-build check of every LPC image: vector table checksum, code read protection word (`sb_lpc11xx_check_image()`) |
| `library_release/` | release instances of libraries for Debug builds (`sb_lpc11xx_add_release_library()`) |

## CMake

Apps include the functions from the library and add one target per build variant:

```cmake
include(${SBLIB_PATH}/../lpc11xx/lpc11xx_firmware.cmake)
sb_lpc11xx_add_app_variant("" FLASH_END 0xF000 SOURCES ${APP_SOURCES} LIBRARIES CMSIS_CORE_LPC11xx_arm sblib_arm)
```

A project with its own linker script, output names or post-build steps (bootloader, bootloaderupdater, some
examples) calls the two functions that `sb_lpc11xx_firmware()` is made of instead:
`sb_lpc11xx_keep_handlers(<target>)` keeps `NMI_Handler` and `HardFault_Handler` global with LTO, so that the boot ROM
checksum in the linker script is right. `sb_lpc11xx_check_image(<target> <binFile> [FLASH_START <address>])` stops
the build if the vector table checksum of the `.bin` is wrong (or, from 0x0, if a code read protection value is set).

The examples, the bootloader and the bootloaderupdater of this repository name `startup_lpc11xx.cpp` and
`libc_stubs.cpp` in their source lists and include `lpc11xx_app_sections.ld` from their own linker scripts.

## MCUXpresso

An MCUXpresso project links this directory as the folder `src/lpc11xx` in its `.project`. All projects use the same
linker scripts from this directory: `lpc11xx_mcux_standalone.ld`, `lpc11xx_mcux_flashstart_0x3000.ld` and
`lpc11xx_mcux_flashstart_0x7000.ld`. Each executable configuration names the script without a path and adds
`-L "${workspace_loc:/${ProjName}/src/lpc11xx}"` (library search path, the linked folder of the project) and
`-Xlinker --require-defined=Reset_Handler`
(the link stops if the start-up code is missing). A project with another flash end or stack reserve adds
`-Xlinker --defsym=SB_FLASH_END=<address>` or `-Xlinker --defsym=SB_STACK_SIZE=<size>` (defaults 0xF000 and 0x800).

| Project | `.project` link |
|---|---|
| app, e.g. `sensors/binary-inputs/in16-bim112` | `SBLIB_LOC/lpc11xx`, project path variable `SBLIB_LOC` = `${PARENT-4-PROJECT_LOC}/software-arm-lib` |
| example, e.g. `examples/example-blink` | `PARENT-2-PROJECT_LOC/lpc11xx` |

The apps expect the library clone as `software-arm-lib` next to the apps clone (the default name of `git clone`).
For a library checked out elsewhere, put a link with this name next to the apps clone (Windows:
`mklink /J <parent of apps>\software-arm-lib <library>`). The path variable `SBLIB_LOC` is defined in each
`.project`; a workspace path variable with the same name does not override it. The IDE does not read the environment
variable `SB_PATH_TO_SBLIB_REPO` of the CMake build.

**Two library states:** start-up code, linker scripts and the post-build image check `check_lpc_image.sh` come from
the linked folder `src/lpc11xx`. Only `libsblib.a` and the include files come from the workspace project `sblib`. If
`sblib` was imported from another checkout than the one `src/lpc11xx` points to, the IDE builds both states together
without a message. Import `sblib` and `CMSIS_CORE_LPC11xx` from the library clone next to the apps.
