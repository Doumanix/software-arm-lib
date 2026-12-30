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

## Setup script (Linux)
[script/setup/selfbus-setup.sh](script/setup/selfbus-setup.sh) sets up a complete LPC11xx build environment on
Linux x86_64 (tested on Ubuntu 24.04, Ubuntu 26.04 and Debian 12). A fresh system may lack git, install it first with
`sudo apt-get install -y git`. For a private repository set up your Git access (e.g. `gh auth login`) before, the
script does not do that. Copy the file into an empty folder and run it there:
```
bash selfbus-setup.sh                 # guided, Enter takes the recommended answer
bash selfbus-setup.sh --yes           # no questions, default profile forks
bash selfbus-setup.sh --dry-run       # only show the plan
```
It checks the system, offers missing packages (`sudo apt-get`, only after asking), clones the apps
(`repos/software-arm-incubation`) and this library next to them (`repos/software-arm-lib`, no submodule) on the
branch of the chosen profile (`--profile forks|selfbus|darthyson|custom`), downloads CMake from
`script/tool-pins.txt` only if the system CMake is older than 3.28, and runs a build check: `build-lpc.cmake` (Arm GNU
Toolchain and Ninja go to `.toolchain/`) and out8-bcu1, optionally the host tests (`--with-host-tests`). The check
uses `SOURCE_DATE_EPOCH=1735689600`, so the image hashes in `setup-report.txt` can be compared. Everything stays in
the folder; `source selfbus-env.sh` sets `ARM_TOOLCHAIN_PATH`, `SB_PATH_TO_SBLIB_REPO` (the library for the CMake
build of the apps) and `PATH`. A stopped run continues where it ended, `--restart` starts again. A run again in the
same folder does not check the steps that are done already (its last line names them); `--restart` checks them again.
`--help` lists all options. Offline tests: `bash script/setup/test/test-setup.sh` (after a run without a failed test
it removes what it created, `--keep` keeps it). A folder of an earlier setup
has the library in the former submodule path `repos/software-arm-incubation/software-arm-lib`: the script then stops
before any step and changes nothing; move that clone to `repos/software-arm-lib` and run the script again with
`--restart`. If both clones exist, it uses `repos/software-arm-lib` and warns about the old one. The profiles
`selfbus` and `darthyson` clone apps that still have the submodule layout: their IDE projects and CMake do not find
the library in `repos/software-arm-lib`, so these apps are to look at only.

For the RP2350 it clones the Pico SDK 2.2.0 to `tools/` (commit checked, no submodules) and builds picotool there,
with USB if `libusb-1.0-0-dev` and `pkg-config` are installed. For debugging it extracts the pinned xPack OpenOCD
(CMSIS-DAP probes, RP2350 and LPC11xx) to `tools/`, checks `arm-none-eabi-gdb` and writes the udev rule
`60-selfbus-debug.rules`; copying it to `/etc/udev/rules.d/` and adding you to `plugdev`/`dialout` needs a yes. The
build check then also builds the RP2350 examples and out8-bcu1 (`build-rp2350-pico2-all`), and `selfbus-env.sh`
sets `PICO_SDK_PATH`, `PICOTOOL_DIR` and `openocd` in `PATH`. `--no-rp` and `--no-debug` leave these parts out.
Without `--probe-check` no hardware is touched; with it OpenOCD only connects to a plugged in probe and reads
(`init`, `targets`, `shutdown`). `--probe-target rp2350|lpc1115` chooses the target and with it
`openocd/sbdap_pico2.cfg` (default) or `openocd/sbdap_lpc1115.cfg`; a check again without it takes the target of the
earlier check in the folder.

### IDE
Step 5 sets up an IDE: `--ide vscode` (default, also with `--yes`), `--ide clion`, `--ide mcuxpresso` (not with
`--yes`) or `--ide none` (no IDE, as before). Without the option the script asks.
Versions, files and SHA-256 are pinned in `script/tool-pins.txt`; each download is checked before it is extracted,
the archive of the IDE is removed after that. Space (Ubuntu 24.04): VS Code with its extensions takes about 1.5 GB,
CLion about 5.8 GB extracted (2 GB archive while it is extracted); a whole setup about 2.5 GB without an IDE, 4 GB with
VS Code, 9.5 GB with CLion. Step 0 asks for at least 4, 6 or 12 GB free; with MCUXpresso for 6 GB in the folder and
4 GB in `/usr/local` (both to be measured).
- **VS Code** goes to `tools/vscode-<version>/` in portable mode (settings and extensions in its `data/`, updates and
  telemetry off)
  with the extensions CMake Tools, C/C++ and Cortex-Debug with its dependencies (debug-tracker-vscode, memory-view,
  rtos-views, peripheral-viewer), installed from the pinned VSIX files, not from the Marketplace. `workspace/code.sh`
  loads `selfbus-env.sh` and opens `workspace/selfbus.code-workspace`. Its folders are the projects of the build check
  (`out8-bcu1` of the apps, with the RP2350 part also `examples/rp2350-smoke` and `examples/rp2350-knx-bcu1`), the
  library and the apps. The code completion of C/C++ takes the
  `compile_commands.json` that the build check wrote for these projects; CMake Tools takes the `CMakePresets.json` of
  each project folder and configures only when asked. At the first start confirm "Trust" for the folders of the
  workspace (Workspace Trust stays on, the extensions start only after it); to build from VS Code choose a preset
  once in each project with "CMake: Select Configure Preset". In `workspace/.vscode/` are two
  tasks to flash the launch target ELF of CMake Tools to the RP2350, `picotool load -x` (board in BOOTSEL mode, only
  if picotool has USB) and OpenOCD `program` with `openocd/sbdap_pico2.cfg` (over the probe), and the debug
  configuration for Cortex-Debug (OpenOCD with the same configuration, `arm-none-eabi-gdb` of the Arm GNU Toolchain).
- **CLion** goes to `tools/clion-<version>/`, the license is yours (or the trial). Start it with `workspace/clion.sh`,
  so it finds the tools of `selfbus-env.sh`, open a project folder with `CMakePresets.json` (e.g.
  `actuators/outputs/out8-bcu1` of the apps) and enable its presets; confirm "Trust Project" at the first start.
  Nothing is written to `.idea/` in the repositories.
- **MCUXpresso** (the IDE of NXP, version 25.6.136) is set up half-automatically, because it needs you three times:
  - Download: NXP offers the installer only with an NXP account. Download `mcuxpressoide-25.6.136.x86_64.deb.bin`
    from [nxp.com/mcuxpresso/ide](https://www.nxp.com/mcuxpresso/ide) and put it into `downloads/` of the setup
    folder. The script waits for it (Enter looks again, `q` stops, `bash selfbus-setup.sh --resume` continues) and
    checks its size and SHA-256 against `script/tool-pins.txt` before anything runs.
  - sudo: one question shows the commands, `sudo apt-get install -y libncurses6 libncursesw6` (only missing ones),
    `chmod +x` of the checked file and `sudo ./mcuxpressoide-25.6.136.x86_64.deb.bin`; only `y` runs them. The
    file is checked once more right before it runs; a symbolic link is refused.
  - License: the installer of NXP shows it in the terminal, you accept it yourself; the script sends no input.

  NXP's installer also installs more with apt and dpkg: `libpython3.8` (through a package source it adds for a while),
  `dfu-util`, LinkServer, the MCU-Link installer, LPCScrypt and SEGGER J-Link (seen on Ubuntu 24.04). NXP installs
  the IDE to `/usr/local/mcuxpressoide-25.6.136`, not into the folder; if that folder is there, nothing is installed.
  The report lists under "Not in the folder" the IDE with its Debian package (`dpkg -S`, remove it with
  `sudo dpkg -r <package>`), the other packages of NXP's installer that are installed and the folders the IDE writes to
  your home folder (`~/mcuxpresso`, `~/.eclipse`, `~/.p2`, `~/.nxp`). NXP recommends a restart after the installation.
  `workspace/mcuxpresso-ws/` gets sblib, `vendor/CMSIS_CORE_LPC11xx`, logging and out8-bcu1 imported from the clones
  without a copy. The IDE rewrites the `.cproject` of these projects whenever it ends (import, headless build, and
  when you close its window; only formatting): do not commit that, reset it with `git checkout -- '*.cproject'` in
  the library and the apps (if you changed nothing else in them). The script does so after its own runs, for the
  files that had no changes before. Start the IDE with `workspace/mcuxpresso.sh` (`SWT_GTK3=0 UBUNTU_MENUPROXY=0`).
  The build check (7j) builds CMSIS_CORE_LPC11xx and sblib in Release and then out8-bcu1 "Release o8 4t" headless
  and fails if the repositories changed. Limits: no LinkServer setup, no debugging in the IDE; if `libpython3.8` is
  still missing after the installer, the GDB of the IDE toolchain may not start; NXP supports Ubuntu 22.04 and 24.04
  only, on other distributions (Debian 12, Ubuntu 26.04) the IDE is not tested and the script continues only after
  a yes.

The IDE files are in `workspace/` of the setup folder, not in the repositories. The build check (7i) starts the IDE with
`--version` (MCUXpresso is not started, 7j builds with it), compares VS Code and its extensions with the pins and checks
the workspace files; debugging on the board stays a manual step. Debugging the LPC11xx is not available yet.

## Setup script (Windows)
[script/setup/selfbus-setup.cmd](script/setup/selfbus-setup.cmd) and
[script/setup/selfbus-setup.ps1](script/setup/selfbus-setup.ps1) set up the LPC11xx and RP2350 build environment on
Windows 11 x64, with the same steps, options, profiles and report as the Linux script. Copy both files into an empty
folder (a short path such as `C:\sb` is best) and run the starter there from `cmd.exe` or PowerShell, or with a
double click (its window then stays open at the end until you press a key; it does not wait from an open console,
with `--yes`, or without a visible window such as in a scheduled task):
```
selfbus-setup.cmd                     # guided, Enter takes the recommended answer
selfbus-setup.cmd --yes               # no questions, default profile forks
selfbus-setup.cmd --dry-run           # only show the plan
```
Ctrl+C stops the script with exit code 130 as on Linux: the programs it runs (curl, git, cmake, ninja, the IDE) end
with it (one that ignores Ctrl+C is ended three seconds later), `setup.log` names the step, and the next start (or
`--resume`) continues at that step.
No administrator rights are needed and nothing is installed into the system, except the MCUXpresso installer with
`--ide mcuxpresso` after a question (see below). The starter takes PowerShell 7.6 or
newer, otherwise it downloads the pinned portable PowerShell to `tools\`; step 3 takes `git` from `PATH`, otherwise
the pinned MinGit; step 4 downloads the Arm GNU Toolchain, Ninja and, if the CMake in `PATH` is older than 3.28,
CMake to `tools\`, all pinned in `script/tool-pins.txt` and checked with their SHA-256 before they are extracted.
For the RP2350 step 4 also clones the Pico SDK 2.2.0 at its pinned commit without submodules and downloads picotool
2.2.0 as the ready Windows build of [raspberrypi/pico-sdk-tools](https://github.com/raspberrypi/pico-sdk-tools), so
no host compiler is needed. Step 6 downloads the xPack OpenOCD, checks the GDB of the Arm GNU Toolchain and looks for a
plugged in CMSIS-DAP probe (SBDAP `1209:da42`, Raspberry Pi Debug Probe `2e8a:000c`): a CMSIS-DAP v2 interface
reports WinUSB to Windows by itself, a CMSIS-DAP v1 interface is a HID device (the SBDAP shows up so); OpenOCD takes
both and no driver is installed. Without a probe the setup only says so. If a probe shows up with neither WinUSB nor
HID (for example after another tool installed a driver for it), assign WinUSB to its CMSIS-DAP interface with
[Zadig](https://zadig.akeo.ie/) yourself; the setup does not change drivers. The build check and `setup-report.txt`
are the same as on Linux (LPC11xx, RP2350 builds, OpenOCD, GDB); `selfbus-env.ps1` (dot-source it) and
`selfbus-env.cmd` (call it) set `ARM_TOOLCHAIN_PATH`, `PICO_SDK_PATH`, `PICOTOOL_DIR`, `SB_PATH_TO_SBLIB_REPO` and
`PATH`. The library is cloned next to the apps as `repos\software-arm-lib`; a folder of an earlier setup with the
library in `repos\software-arm-incubation\software-arm-lib` stops as on Linux. `--no-rp` and
`--no-debug` leave out the RP2350 part and the debug tools. `--probe-check [--probe-target rp2350|lpc1115]` connects
OpenOCD with `openocd/sbdap_pico2.cfg` or `openocd/sbdap_lpc1115.cfg` to a plugged in probe and target and only reads
(`init`, `targets`, `shutdown`); without it the setup touches no hardware. The script only reports whether long paths
are enabled, it changes nothing. Step 0 warns about a folder path longer than 19 characters also with long paths
enabled: the Arm GNU Toolchain fails at 260 characters anyway, and a build puts the folder path twice into its longest
file names. Microsoft Defender scans every extracted file, so extracting the Arm GNU Toolchain
takes a while; the script adds no exclusion. Windows 10 is not tested (the script continues after a yes or with
`--force-distro`), ARM64 is not supported. Offline tests:
`pwsh -NoProfile -File script/setup/test/test-setup.ps1 <new folder>`; give a short new folder (at most 17 characters,
such as `C:\sbtest`), otherwise the test of the folder path limit is skipped. After a run without a failed test it
removes what it created, `-Keep` keeps it.

### IDE (Windows)
Step 5 sets up an IDE as on Linux: `--ide vscode` (default, also with `--yes`), `--ide clion`, `--ide mcuxpresso` (not
with `--yes`) or `--ide none`; without the option the script asks. The ZIP of VS Code (`win32-x64`) or CLion
(`.win.zip`) and the VSIX files are pinned in `script/tool-pins.txt`, checked with their SHA-256 before they are
extracted or installed, and the ZIP is removed after that. Space (Windows
11): VS Code with its extensions takes about 1.4 GB, CLion about 6.7 GB extracted (2.4 GB archive while it is
extracted); a whole setup about 2.8 GB without an IDE, 4.3 GB with VS Code, 9.5 GB with CLion. Step 0 asks for at least
4, 6 or 14 GB free.
- **VS Code** goes to `tools\vscode-<version>\` in portable mode: its `data\` folder keeps settings, extensions,
  caches and temporary files, nothing goes to `%APPDATA%` or `%USERPROFILE%\.vscode`. The settings and the seven
  extensions are the same as on Linux (C/C++ as its `win32-x64` VSIX). `workspace\code.cmd` loads `selfbus-env.cmd`
  and opens `workspace\selfbus.code-workspace` (same folders and settings as on Linux); `workspace\.vscode\` has the
  two RP2350 flash tasks (`picotool.exe load -x`, OpenOCD `program`) and the Cortex-Debug configuration with
  `openocd.exe` and `arm-none-eabi-gdb.exe` of the setup.
- **CLion** goes to `tools\clion-<version>\`, the license is yours (or the trial). Start it with
  `workspace\clion.cmd`, so it finds the tools of `selfbus-env.cmd`, and open a project folder with
  `CMakePresets.json`; nothing is written to `.idea\` in the repositories. CLion itself keeps its settings, caches
  and logs in your user profile (`%APPDATA%\JetBrains`, `%LOCALAPPDATA%\JetBrains`), as any CLion does.
- **MCUXpresso** (version 25.6.136) is set up half-automatically as on Linux:
  - Download: download `MCUXpressoIDE_25.6.136.exe` with your NXP account from
    [nxp.com/mcuxpresso/ide](https://www.nxp.com/mcuxpresso/ide) and put it into `downloads\` of the setup folder. The
    script waits for it (Enter looks again, `q` stops, `selfbus-setup.cmd --resume` continues) and checks its size and
    SHA-256 against `script/tool-pins.txt` before anything runs; a link is refused.
  - Administrator rights: one question (default no) names the installer; only `y` runs it with
    `Start-Process -Verb RunAs`, Windows asks with UAC. The file is checked once more right before it runs.
  - License: the installer of NXP shows it in its window, you accept it yourself; the script sends no input and
    chooses no option. Keep its folder `C:\nxp\MCUXpressoIDE_25.6.136`.

  If that folder holds the IDE 25.6.136 already (the version is read from its product plugin), nothing is installed.
  NXP's installer also installs LinkServer, the MCU-Link installer, LPCScrypt and USB drivers of debug probes. The
  report lists under "Not in the folder" the IDE folder with its uninstaller (`unins000.exe`, or Windows settings,
  Apps), the other folders in `C:\nxp` and the folders the IDE writes to your user profile (`.eclipse`, `.p2`,
  `.nxp`, `mcuxpresso`, `Documents\MCUXpressoIDE_25.6.136`). The installer needs about 1.1 GB in `downloads\`
  (step 0 asks for 6 GB in the folder), the IDE about 2.4 GB on the drive of `C:\nxp` (step 0 asks for 4 GB there).
  `workspace\mcuxpresso-ws\` gets sblib, `vendor\CMSIS_CORE_LPC11xx`, logging and out8-bcu1 imported from the
  clones without a copy, headless with `mcuxpressoidec.exe` (no window, time limit); the `.cproject` rewrites of the
  IDE are reset as on Linux, only for files that had no changes before. Start the IDE with
  `workspace\mcuxpresso.cmd`. The build check (7j) builds CMSIS_CORE_LPC11xx and sblib in Release and then out8-bcu1
  "Release o8 4t" headless and fails if a build has errors or the repositories changed. No LinkServer setup and no
  debugging in the IDE.

The starters in `workspace\` start the IDE and end, so no console window has to stay open. The build check (7i)
starts VS Code and CLion only with `--version` (no window; CLion with a time limit, its version line may come after
warnings of its runtime), compares VS Code, its commit and extensions or the CLion version with the pins, finds the
MCUXpresso IDE of the pinned version and checks that the files in `workspace\` are there and valid JSON.

## Unit tests of the sblib
For unit testing of the sblib, the following projects must be imported into the workspace and opened:  
- [lib-test-cases](test/lib-test-cases)  
- [sblib-test](test/sblib)  
- [sblib](sblib)  
- [Catch](Catch)

## RP2350 / RP2354 (in development)

Build with `SBLIB_MCU=RP2350` (presets `rp2350-pico2`, see `examples/rp2350-*`). The Pico SDK is an
external dependency, exactly version 2.2.0 (commit `a1438dff1d38bd9c65dbd693f0e5db4b9ae91779`).
Clone [raspberrypi/pico-sdk](https://github.com/raspberrypi/pico-sdk) at tag `2.2.0` without submodules,
then set `PICO_SDK_PATH` to that directory (CMake `-D` takes precedence over the environment).
Alternatively configure with `-DPICO_SDK_FETCH_FROM_GIT=ON`; only tag `2.2.0` is accepted and SDK
submodules are not fetched. In CLion set the environment in the RP CMake profile and use a fresh
build directory after changing SDK location. LPC builds do not need the SDK. RP host tests also
use `PICO_SDK_PATH`, without importing the SDK cross compiler. Host unit tests of the RP2350 port:
[test/rp2350-host](test/rp2350-host). Licenses of the third-party components and what to include
when distributing RP2350 firmware: [doc/rp2350/third-party-notices.md](doc/rp2350/third-party-notices.md).

## Contributing

- Contributions are welcome!
- Please submit a pull request or open an issue for any bugs or feature requests.
- Please try to follow the existing code style and conventions when contributing.
- An MCUxpresso code style formatter can be found in the [software-arm-incubation](https://github.com/selfbus/software-arm-incubation/blob/main/mcuxpresso-code-style-formatter.xml)
  repository. It can be imported into the MCUxpresso IDE via:  
  `Window -> Preferences -> C/C++ -> Code Style -> Formatter -> Import...`.