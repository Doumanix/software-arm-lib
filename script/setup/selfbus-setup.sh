#!/usr/bin/env bash
# Guided setup of the Selfbus build environment for the LPC11xx and the RP2350 on Linux (x86_64, Ubuntu 24.04, Ubuntu
# 26.04 and Debian 12).
#
# Put this file into an empty folder and start it there: bash selfbus-setup.sh [options]
# Everything is written below that folder (only the optional "sudo apt-get install" asks first):
#   repos/software-arm-incubation/    apps on the branch of the profile
#   repos/software-arm-lib/           the library on the branch of the profile, next to the apps (no submodule)
#   tools/cmake-<version>/            only if the system CMake is older than 3.28
#   tools/pico-sdk-<version>/         Pico SDK at the pinned tag and commit, without submodules (not with --no-rp)
#   tools/picotool-<version>/         picotool built from source (not with --no-rp)
#   tools/ninja-<version>/            only if there is no ninja in PATH to build picotool
#   tools/openocd-<version>/          xPack OpenOCD for CMSIS-DAP probes, RP2350 and LPC11xx (not with --no-debug)
#   tools/vscode-<version>/           VS Code in portable mode with the pinned extensions in data/ (--ide vscode)
#   tools/clion-<version>/            CLion, the license is up to the developer (--ide clion)
#   workspace/                        starter code.sh or clion.sh that loads selfbus-env.sh; for VS Code also
#                                     selfbus.code-workspace and .vscode/ with the flash tasks and the debug setup
#   downloads/                        downloads, each checked with its SHA-256 before it is extracted
#                                     (the MCUXpresso installer: download it yourself, see --ide mcuxpresso)
#   60-selfbus-debug.rules            udev rule for the probes; copied to /etc/udev/rules.d/ only after asking
#   selfbus-env.sh                    source it to get ARM_TOOLCHAIN_PATH, PICO_SDK_PATH, PICOTOOL_DIR,
#                                     SB_PATH_TO_SBLIB_REPO and PATH
#   setup-state.txt, setup.log, setup-report.txt
# Only with --ide mcuxpresso and after asking, sudo runs the installer of NXP: the IDE goes to
#   /usr/local/mcuxpressoide-<version>/, not into the folder; you accept its license in the installer.
# The Arm GNU Toolchain (with GDB) and Ninja are not pinned here: script/build-lpc.cmake of the library downloads them
# to <lib>/.toolchain/. CMake, Pico SDK, picotool, OpenOCD, VS Code with its extensions and CLion are pinned in
# script/tool-pins.txt of the library, the MCUXpresso IDE with its file name, size and SHA-256.
#
# Steps: 0 checks, 1 profile, 2 system packages, 3 repositories, 4 tools (CMake, 4b Pico SDK, 4c picotool), 5 IDE
# (VS Code, CLion or MCUXpresso with --ide, workspace/), 6 debug tools (6a OpenOCD, 6b udev rule, 6c GDB), 7 build
# check and report (LPC11xx, RP2350, OpenOCD, GDB, IDE, MCUXpresso build; a probe only with --probe-check). An
# interrupted run continues at the first open step.
#
# Test hooks (only for script/setup/test/, not for normal use):
#   SB_SETUP_OS_RELEASE=<file>             instead of /etc/os-release
#   SB_SETUP_ARCH=<arch>                   instead of uname -m
#   SB_SETUP_FAKE_FREE_KB=<n>              free space in KiB
#   SB_SETUP_FAKE_USR_LOCAL=<dir>          instead of /usr/local, the folder of the MCUXpresso IDE
#   SB_SETUP_FAKE_USR_LOCAL_FREE_KB=<n>    free space in KiB there
#   SB_SETUP_FAKE_UDEV_RULES_DIR=<dir>     instead of /etc/udev/rules.d
#   SB_SETUP_FAKE_GROUPS="<list>"          groups of the user instead of id -nG
#   SB_SETUP_FAKE_NET=ok|fail              result of the network check
#   SB_SETUP_FAKE_CMAKE_VERSION=<v>|none   version of the system CMake
#   SB_SETUP_FAKE_APT_CMAKE_VERSION=<v>    CMake version the package manager offers
#   SB_SETUP_FAKE_INSTALLED_PKGS="<list>"  installed system packages
#   SB_SETUP_FAKE_CMAKE_BASE_URL=<url>     download CMake from here (file:// works), the SHA-256 is checked anyway
#   SB_SETUP_FAKE_NINJA_BASE_URL=<url>     the same for Ninja
#   SB_SETUP_FAKE_PICO_SDK_GIT_URL=<url>   clone the Pico SDK from here (local path works), the commit is checked anyway
#   SB_SETUP_FAKE_PICOTOOL_GIT_URL=<url>   the same for picotool
#   SB_SETUP_FAKE_OPENOCD_BASE_URL=<url>   download OpenOCD from here (file:// works), the SHA-256 is checked anyway
#   SB_SETUP_FAKE_VSCODE_BASE_URL=<url>    the same for VS Code
#   SB_SETUP_FAKE_VSCODE_EXT_BASE_URL=<url> the same for all VSIX files of the VS Code extensions
#   SB_SETUP_FAKE_CLION_BASE_URL=<url>     the same for CLion
#   SB_SETUP_FAKE_DOWNLOAD_TIMEOUT=<s>     seconds without download progress and for a connection attempt instead
#                                          of 60 and 30

set -euo pipefail

# Profiles: library and apps repository with branch. The library is cloned next to the apps as
# repos/software-arm-lib, the apps use no submodule.
SB_FORKS_BRANCH="RP235x-compatibility"
SB_PROFILES=(forks selfbus darthyson custom)
SB_DEFAULT_PROFILE="forks"
# IDE of step 5; MCUXpresso is installed half-automatically (download with an NXP account, sudo, license), so not
# with --yes
SB_IDES=(none vscode clion mcuxpresso)
SB_DEFAULT_IDE="vscode"
declare -A SB_PROFILE_LIB_URL=(
    [forks]="https://github.com/Doumanix/software-arm-lib.git"
    [selfbus]="https://github.com/selfbus/software-arm-lib.git"
    [darthyson]="https://github.com/Darthyson/software-arm-lib.git"
)
declare -A SB_PROFILE_LIB_BRANCH=([forks]="$SB_FORKS_BRANCH" [selfbus]="main" [darthyson]="dev/lib-refactor")
declare -A SB_PROFILE_APPS_URL=(
    [forks]="https://github.com/Doumanix/software-arm-incubation.git"
    [selfbus]="https://github.com/selfbus/software-arm-incubation.git"
    [darthyson]="https://github.com/Darthyson/software-arm-incubation.git"
)
declare -A SB_PROFILE_APPS_BRANCH=([forks]="$SB_FORKS_BRANCH" [selfbus]="main" [darthyson]="dev/apps-lib-refactor")
declare -A SB_PROFILE_TEXT=(
    [forks]="public forks with the CMake build (recommended)"
    [selfbus]="Selfbus upstream main (submodule layout: IDE and CMake miss the library, to look at only)"
    [darthyson]="Darthyson dev/*lib-refactor (submodule layout: IDE and CMake miss the library, to look at only)"
    [custom]="own URLs and branches (--lib-url, --lib-branch, --apps-url, --apps-branch)"
)

# Fixed time stamp for the build check, so that the image hashes can be compared (2025-01-01 00:00:00 UTC)
SB_SOURCE_DATE_EPOCH=1735689600
SB_MIN_CMAKE="3.28"
# Free space in GB by IDE: below the minimum the setup stops, below the warning it only warns. Measured on Ubuntu
# 24.04: a run takes about 2.5 GB without an IDE, 3.9 GB with VS Code and 9.5 GB with CLion (5.8 GB extracted, its
# 2 GB archive until it is extracted). MCUXpresso: the folder as without an IDE plus 2 GB for the installer in
# downloads/; the IDE itself goes to /usr/local, which needs SB_MCUXPRESSO_MIN_FREE_GB GB (both to be measured)
declare -A SB_MIN_FREE_GB=([none]=4 [vscode]=6 [clion]=12 [mcuxpresso]=6)
declare -A SB_WARN_FREE_GB=([none]=10 [vscode]=12 [clion]=18 [mcuxpresso]=12)
declare -A SB_SETUP_SIZE=([none]="about 2.5 GB" [vscode]="about 4 GB with VS Code" [clion]="about 9.5 GB with CLion"
                          [mcuxpresso]="about 4 GB with the MCUXpresso installer, to be measured")
declare -A SB_IDE_WITH=([none]="without an IDE" [vscode]="with VS Code" [clion]="with CLion"
                        [mcuxpresso]="with MCUXpresso")
SB_MCUXPRESSO_MIN_FREE_GB=4
# Page of the MCUXpresso IDE at NXP, its downloads need an NXP account
SB_MCUXPRESSO_PAGE="https://www.nxp.com/mcuxpresso/ide"
# Time limits of a headless run of the IDE in seconds: the import, and one build in step 7j
SB_MCUXPRESSO_IMPORT_TIMEOUT=900
SB_MCUXPRESSO_BUILD_TIMEOUT=3600
# Builds of step 7j, <project>/<configuration> of -cleanBuild, one headless run each in this order. -cleanBuild does
# not build the referenced projects: "Release o8 4t" of out8-bcu1 links -lCMSIS_CORE_LPC11xx -lsblib from
# ${workspace_loc:/CMSIS_CORE_LPC11xx/Release} and ${workspace_loc:/sblib/Release} (its .cproject), so these two come
# first; it needs no logger. One run per build names the build that fails.
SB_MCUXPRESSO_BUILDS=("CMSIS_CORE_LPC11xx/Release" "sblib/Release" "out8-bcu1/Release o8 4t")
SB_SUPPORTED_DISTROS=("ubuntu 24.04" "ubuntu 26.04" "debian 12")
SB_PACKAGES=(git curl ca-certificates xz-utils unzip tar coreutils)
# Without these picotool is built without USB
SB_PACKAGES_USB=(libusb-1.0-0-dev pkg-config)

# USB IDs (vendor:product) of the udev rule in step 6
SB_UDEV_RULES_NAME="60-selfbus-debug.rules"
# Raspberry Pi Debug Probe, CMSIS-DAP (raspberrypi/debugprobe, src/usb_descriptors.c)
SB_USB_ID_DEBUG_PROBE="2e8a:000c"
# RP2350 in BOOTSEL mode, used by picotool (RP2350 Datasheet RP-008373-DS-3, 5.6 p. 369: idProduct 0x000f; 5.7.1
# p. 376)
SB_USB_ID_RP2350_BOOT="2e8a:000f"
# SBDAP, CMSIS-DAP: VID 0x1209 (pid.codes), PID 0xda42, as the probe reports it (USB device descriptor)
SB_USB_ID_SBDAP="1209:da42"
SB_TOOLS=(git curl tar unzip xz sha256sum)
SB_STEPS=(0 1 2 3 4 5 6 7)

SB_ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
SB_START_DIR="$(pwd -P)"
SB_LOG="$SB_ROOT/setup.log"
SB_STATE="$SB_ROOT/setup-state.txt"
SB_ENV_FILE="$SB_ROOT/selfbus-env.sh"
SB_REPORT="$SB_ROOT/setup-report.txt"
SB_APPS_DIR="$SB_ROOT/repos/software-arm-incubation"
SB_TOOLS_DIR="$SB_ROOT/tools"
SB_DOWNLOADS="$SB_ROOT/downloads"

# Options and state
SB_YES=0
SB_DRY_RUN=0
SB_PROBE_CHECK=0
# Target of the probe check (--probe-target); empty: the target of the earlier check in the state, else rp2350
SB_PROBE_TARGET=""
SB_PROBE_TARGETS=(rp2350 lpc1115)
# OpenOCD configuration of the library in openocd/ for each target of the probe check
declare -A SB_PROBE_CFG=([rp2350]="sbdap_pico2.cfg" [lpc1115]="sbdap_lpc1115.cfg")
SB_RESTART=0
SB_RESUME=0
SB_ALLOW_SUDO=0
SB_STOP_AFTER=""
declare -A SB_OPT=([profile]="" [lib_url]="" [lib_branch]="" [apps_url]="" [apps_branch]="" [with_host_tests]="0"
                   [force_distro]="0" [no_download]="0" [no_rp]="0" [no_debug]="0" [ide]="")
declare -A SB_CLI=()
declare -A SB_STATE_VALUES=()
declare -A SB_RESULT=()
declare -A SB_PIN=()
SB_DONE=" "
# Steps that this run skipped because an earlier run had done them; they are not checked again
SB_SKIPPED=()
SB_STEP="-"
# Groups added in this run (step 6b), they apply after logging in again
SB_GROUPS_ADDED=""

usage() {
    cat <<'EOF'
Usage: bash selfbus-setup.sh [options]

Sets up the Selfbus build environment for the LPC11xx and the RP2350 in the folder of this script (Linux x86_64).

  --profile <name>       forks (default), selfbus, darthyson or custom
  --lib-url <url>        library repository for the profile custom (URL, file:// or local path)
  --lib-branch <branch>  library branch for the profile custom
  --apps-url <url>       apps repository for the profile custom
  --apps-branch <branch> apps branch for the profile custom
  --yes                  no questions, take the recommended answers; no sudo unless --allow-sudo
  --allow-sudo           allow "sudo apt-get install" for missing packages together with --yes
  --force-distro         continue on a distribution that is not tested
  --with-host-tests      also build and run the host tests of the library (needs build-essential)
  --no-download          the build check downloads nothing (-DSB_NO_DOWNLOAD=ON for build-lpc.cmake)
  --no-rp                only the LPC11xx: no Pico SDK, no picotool, no RP2350 build check
  --no-debug             no debug tools: no OpenOCD, no udev rule, no GDB check
  --ide <name>           IDE of step 5: vscode (default), clion, mcuxpresso (not with --yes) or none
  --probe-check          with a plugged in probe and target: OpenOCD only connects and reads (init, targets,
                         shutdown); no flash, no reset. Without this option the setup touches no hardware.
  --probe-target <name>  target of --probe-check: rp2350 (default, openocd/sbdap_pico2.cfg) or lpc1115
                         (openocd/sbdap_lpc1115.cfg); without it the target of the earlier check in this folder
  --dry-run              only show the plan, write nothing but setup.log
  --restart              start again at step 0 (keeps repositories and tools, the old state goes to setup-state.txt.old)
  --resume               continue the earlier run in this folder (as without the option); stops if there is none
  --stop-after <step>    stop after this step, 0 to 7 or 4b (for tests)
  --help                 this text
EOF
}

log_line() {
    printf '[%(%Y-%m-%d %H:%M:%S)T] %s\n' -1 "$*" >> "$SB_LOG"
}

say() {
    if [[ $SB_STEP == "-" ]]; then
        printf '%s\n' "$*"
        log_line "$*"
    else
        printf '[%s] %s\n' "$SB_STEP" "$*"
        log_line "[$SB_STEP] $*"
    fi
}

warn() {
    say "WARNING: $*"
}

# Stops the script with a message; <code> 2 = stopped by a check or an answer, 3 = packages missing, 4 = repository
# conflict, 5 = build check failed
die() {
    local code=$1
    shift
    say "ERROR: $*"
    exit "$code"
}

# Output of run_logged to the terminal and to the log. It is in the process group of the command: on INT or TERM it
# goes on reading until the command ends and then exits with 130 or 143.
log_output() {
    local line signal=0
    trap 'signal=130' INT
    trap 'signal=143' TERM
    while true; do
        if IFS= read -r line; then
            printf '%s\n' "$line"
            log_line "$line"
        elif (($? <= 128)); then
            break
        fi
    done
    if ((signal != 0)); then
        exit "$signal"
    fi
}

# Runs a command, its output goes to the terminal and to the log; returns the exit code of the command.
# Commands such as ninja catch INT and end with an error code; bash then does not run the INT trap, because it takes
# the signal as handled by the command. The status of log_output tells the signal, so it ends in on_signal, not in die.
# When the script ignores INT (started with "&" from a script, nohup), neither sees it, but ninja (1.12 and later) and
# cmake still stop and end with 130; so the status 130 or 143 of the command counts as an interruption too, also when
# a command ends with it on its own.
run_logged() {
    local status code
    log_line "> $*"
    set +e
    "$@" 2>&1 | log_output
    status=("${PIPESTATUS[@]}")
    set -e
    for code in "${status[1]}" "${status[0]}"; do
        case $code in
            130) on_signal INT 130 ;;
            143) on_signal TERM 143 ;;
        esac
    done
    return "${status[0]}"
}

# Runs a command in a directory, see run_logged
run_in() {
    local dir=$1
    shift
    run_logged env -C "$dir" "$@"
}

# ask <question> <default>: the answer is in SB_ANSWER; Enter or --yes takes the default. Without any input (end of
# file, no terminal) SB_ANSWER_EOF is 1 and the default is taken too; only use this for harmless defaults.
ask() {
    local answer=""
    SB_ANSWER_EOF=0
    if [[ $SB_YES == 1 ]]; then
        SB_ANSWER=$2
        log_line "$1 -> $2 (--yes)"
        return
    fi
    printf '%s [%s]: ' "$1" "$2"
    if ! IFS= read -r answer && [[ -z $answer ]]; then
        printf '\n'
        SB_ANSWER_EOF=1
    fi
    if [[ -z $answer ]]; then
        answer=$2
    fi
    SB_ANSWER=$answer
    if [[ $SB_ANSWER_EOF == 1 ]]; then
        log_line "$1 -> (no answer)"
    else
        log_line "$1 -> $answer"
    fi
}

# confirm <question> <y|n>: returns 0 for yes. Without any input the answer is no, whatever the default
# (a yes may run sudo or continue on an untested system).
confirm() {
    local hint="y/N"
    if [[ $2 == y ]]; then
        hint="Y/n"
    fi
    ask "$1 ($hint)" "$2"
    if [[ $SB_ANSWER_EOF == 1 ]]; then
        say "no answer, taken as no"
        return 1
    fi
    [[ ${SB_ANSWER,,} == y || ${SB_ANSWER,,} == yes ]]
}

# version_ge <a> <b>: returns 0 if version a >= b (numeric parts, suffixes such as -rc1 are ignored)
version_ge() {
    local -a a b
    local i x y
    IFS=. read -r -a a <<< "${1%%[-+~]*}"
    IFS=. read -r -a b <<< "${2%%[-+~]*}"
    for i in 0 1 2; do
        x=${a[i]:-0}
        y=${b[i]:-0}
        x=${x//[!0-9]/}
        y=${y//[!0-9]/}
        x=$((10#${x:-0}))
        y=$((10#${y:-0}))
        if ((x > y)); then
            return 0
        elif ((x < y)); then
            return 1
        fi
    done
    return 0
}

# True if <url> is a local path (not scheme://... and not user@host:...)
is_local_path() {
    [[ $1 != *://* && ! $1 =~ ^[^/]+@[^/]+: ]]
}

# Compares two repository URLs; local paths are compared as resolved directories
same_url() {
    local a=$1 b=$2
    if [[ $a == "$b" ]]; then
        return 0
    fi
    if is_local_path "$a" && is_local_path "$b" && [[ -d $a && -d $b ]]; then
        [[ $a -ef $b ]]
        return
    fi
    return 1
}

# Reads ID, VERSION_ID and PRETTY_NAME from os-release without executing it
read_os_release() {
    local file=${SB_SETUP_OS_RELEASE:-/etc/os-release} key value
    SB_OS_ID=""
    SB_OS_VERSION=""
    SB_OS_NAME="unknown distribution (no $file)"
    if [[ ! -r $file ]]; then
        return
    fi
    while IFS='=' read -r key value; do
        value=${value%$'\r'}
        value=${value#\"}
        value=${value%\"}
        value=${value#\'}
        value=${value%\'}
        case $key in
            ID) SB_OS_ID=$value ;;
            VERSION_ID) SB_OS_VERSION=$value ;;
            PRETTY_NAME) SB_OS_NAME=$value ;;
        esac
    done < "$file"
}

distro_supported() {
    local entry
    for entry in "${SB_SUPPORTED_DISTROS[@]}"; do
        if [[ "$SB_OS_ID $SB_OS_VERSION" == "$entry" ]]; then
            return 0
        fi
    done
    return 1
}

host_arch() {
    if [[ -n ${SB_SETUP_ARCH:-} ]]; then
        printf '%s\n' "$SB_SETUP_ARCH"
    else
        uname -m
    fi
}

free_kb() {
    if [[ -n ${SB_SETUP_FAKE_FREE_KB:-} ]]; then
        printf '%s\n' "$SB_SETUP_FAKE_FREE_KB"
        return
    fi
    free_kb_in "$SB_ROOT"
}

# Free space in KiB in the file system of <dir>, or of its nearest existing parent
free_kb_in() {
    local dir=$1 _ avail
    while [[ ! -d $dir && $dir == /?* ]]; do
        dir=${dir%/*}
        dir=${dir:-/}
    done
    df -Pk -- "$dir" | {
        read -r _
        read -r _ _ _ avail _
        printf '%s\n' "$avail"
    }
}

# Folder of the MCUXpresso IDE installations (NXP installs to /usr/local/mcuxpressoide-<version>)
mcuxpresso_prefix() {
    printf '%s\n' "${SB_SETUP_FAKE_USR_LOCAL:-/usr/local}"
}

net_ok() {
    case ${SB_SETUP_FAKE_NET:-} in
        ok) return 0 ;;
        fail) return 1 ;;
    esac
    curl --head --silent --fail --max-time 15 --output /dev/null https://github.com
}

# Version of the CMake in PATH, empty if there is none
system_cmake_version() {
    local line
    if [[ -n ${SB_SETUP_FAKE_CMAKE_VERSION:-} ]]; then
        if [[ $SB_SETUP_FAKE_CMAKE_VERSION != none ]]; then
            printf '%s\n' "$SB_SETUP_FAKE_CMAKE_VERSION"
        fi
        return
    fi
    if command -v cmake > /dev/null 2>&1; then
        line=$(cmake --version 2>/dev/null | head -n 1) || true
        printf '%s\n' "${line##* }"
    fi
}

# CMake version the package manager would install, empty if unknown
apt_cmake_version() {
    local key value
    if [[ -n ${SB_SETUP_FAKE_APT_CMAKE_VERSION:-} ]]; then
        printf '%s\n' "$SB_SETUP_FAKE_APT_CMAKE_VERSION"
        return
    fi
    if ! command -v apt-cache > /dev/null 2>&1; then
        return
    fi
    apt-cache policy cmake 2>/dev/null | while read -r key value; do
        if [[ $key == Candidate: && $value != "(none)" ]]; then
            value=${value#*:}
            printf '%s\n' "${value%%-*}"
        fi
    done
}

# Command that shows that a package is installed, for systems without dpkg
declare -A SB_PACKAGE_COMMAND=([git]=git [curl]=curl [xz-utils]=xz [unzip]=unzip [tar]=tar [coreutils]=sha256sum
                               [cmake]=cmake [build-essential]=make [pkg-config]=pkg-config)

package_installed() {
    local pkg=$1 status
    if [[ -n ${SB_SETUP_FAKE_INSTALLED_PKGS+set} ]]; then
        [[ " $SB_SETUP_FAKE_INSTALLED_PKGS " == *" $pkg "* ]]
        return
    fi
    if command -v dpkg-query > /dev/null 2>&1; then
        status=$(dpkg-query -W -f='${Status}' "$pkg" 2>/dev/null) || true
        [[ $status == "install ok installed" ]]
        return
    fi
    if [[ -z ${SB_PACKAGE_COMMAND[$pkg]:-} ]]; then
        return 0
    fi
    command -v "${SB_PACKAGE_COMMAND[$pkg]}" > /dev/null 2>&1
}

# Reads <file> (KEY=VALUE, rules in its header) into SB_PIN
read_pins() {
    local file=$1 line key number=0
    SB_PIN=()
    while IFS= read -r line || [[ -n $line ]]; do
        number=$((number + 1))
        line=${line%$'\r'}
        if [[ $line =~ ^[[:space:]]*(#.*)?$ ]]; then
            continue
        fi
        if [[ $line == *[][\;]* ]]; then
            die 2 "$file:$number: unsupported character"
        fi
        if [[ ! $line =~ ^([A-Z0-9_]+)=(.*)$ ]]; then
            die 2 "$file:$number: expected KEY=VALUE, found '$line'"
        fi
        key=${BASH_REMATCH[1]}
        if [[ -n ${SB_PIN[$key]+set} ]]; then
            die 2 "$file:$number: duplicate key $key"
        fi
        SB_PIN[$key]=${BASH_REMATCH[2]}
    done < "$file"
}

# Checks that the download pins of <tool> (CMAKE, NINJA, ...) exist and that the base URL and a file name with a
# version number contain the version. With "ide" one of the two is enough (JetBrains has no version in the base URL),
# and the commit <tool>_COMMIT counts instead of the version if there is one (the download folder of VS Code).
check_download_pins() {
    local file=$1 tool=$2 key version
    for key in "${tool}_VERSION" "${tool}_BASE_URL" "${tool}_LINUX_X86_64_FILE" "${tool}_LINUX_X86_64_SHA256"; do
        if [[ -z ${SB_PIN[$key]:-} ]]; then
            die 2 "$file: missing value for $key"
        fi
    done
    version=${SB_PIN[${tool}_VERSION]}
    if [[ ${3:-} == ide ]]; then
        if [[ -n ${SB_PIN[${tool}_COMMIT]:-} ]]; then
            if [[ ! ${SB_PIN[${tool}_COMMIT]} =~ ^[0-9a-f]{40}$ ]]; then
                die 2 "$file: ${tool}_COMMIT is not a commit hash (40 lower-case hex digits)"
            fi
            version=${SB_PIN[${tool}_COMMIT]}
        fi
        if [[ ${SB_PIN[${tool}_BASE_URL]} != *"$version"* && ${SB_PIN[${tool}_LINUX_X86_64_FILE]} != *"$version"* ]]
        then
            die 2 "$file: neither ${tool}_BASE_URL nor ${tool}_LINUX_X86_64_FILE contains $version"
        fi
    fi
    for key in "${tool}_BASE_URL" "${tool}_LINUX_X86_64_FILE"; do
        if [[ ${3:-} != ide && ${SB_PIN[$key]} != *"$version"* &&
              ( $key == *_BASE_URL || ${SB_PIN[$key]} =~ [0-9]\.[0-9] ) ]]; then
            die 2 "$file: $key does not contain the version $version of ${tool}_VERSION"
        fi
    done
    if [[ ${SB_PIN[${tool}_BASE_URL]} != https://* ]]; then
        die 2 "$file: ${tool}_BASE_URL must start with https://"
    fi
    if [[ ! ${SB_PIN[${tool}_LINUX_X86_64_SHA256]} =~ ^[0-9a-f]{64}$ ]]; then
        die 2 "$file: ${tool}_LINUX_X86_64_SHA256 is not a SHA-256 (64 lower-case hex digits)"
    fi
}

# Checks the pins of VS Code (with its commit) and of the extensions in VSCODE_EXTENSIONS: download pins and the
# extension ID VSCODE_EXT_<name>_ID. Each name in VSCODE_EXT_<name>_DEPENDS must come before <name>, so that no
# dependency comes from the Marketplace. SB_VSCODE_EXTENSIONS gets the names in the order of the installation.
check_vscode_pins() {
    local file=$1 name need before=" "
    local -a needs
    check_download_pins "$file" VSCODE ide
    for name in VSCODE_COMMIT VSCODE_EXTENSIONS; do
        if [[ -z ${SB_PIN[$name]:-} ]]; then
            die 2 "$file: missing value for $name"
        fi
    done
    read -r -a SB_VSCODE_EXTENSIONS <<< "${SB_PIN[VSCODE_EXTENSIONS]}"
    for name in "${SB_VSCODE_EXTENSIONS[@]}"; do
        if [[ ! $name =~ ^[A-Z0-9_]+$ ]]; then
            die 2 "$file: VSCODE_EXTENSIONS: '$name' is not a name of A-Z, 0-9 and _"
        fi
        check_download_pins "$file" "VSCODE_EXT_$name"
        if [[ ! ${SB_PIN[VSCODE_EXT_${name}_ID]:-} =~ ^[A-Za-z0-9-]+\.[A-Za-z0-9-]+$ ]]; then
            die 2 "$file: VSCODE_EXT_${name}_ID is not an extension ID (<publisher>.<name>)"
        fi
        read -r -a needs <<< "${SB_PIN[VSCODE_EXT_${name}_DEPENDS]:-}"
        for need in "${needs[@]}"; do
            if [[ $before != *" $need "* ]]; then
                die 2 "$file: VSCODE_EXT_${name}_DEPENDS: $need must come before $name in VSCODE_EXTENSIONS"
            fi
        done
        before+="$name "
    done
}

# Checks the pins of a Git source <tool> (PICO_SDK, PICOTOOL): tag = version, the commit of the tag is the pin
check_git_pins() {
    local file=$1 tool=$2 key
    for key in "${tool}_VERSION" "${tool}_COMMIT" "${tool}_GIT_URL"; do
        if [[ -z ${SB_PIN[$key]:-} ]]; then
            die 2 "$file: missing value for $key"
        fi
    done
    if [[ ${SB_PIN[${tool}_GIT_URL]} != https://* ]]; then
        die 2 "$file: ${tool}_GIT_URL must start with https://"
    fi
    if [[ ! ${SB_PIN[${tool}_COMMIT]} =~ ^[0-9a-f]{40}$ ]]; then
        die 2 "$file: ${tool}_COMMIT is not a commit hash (40 lower-case hex digits)"
    fi
}

# Checks the pins of the MCUXpresso IDE: version, file name with the version, SHA-256 and size in bytes. There is no
# base URL, the developer downloads the file with an NXP account.
check_mcuxpresso_pins() {
    local file=$1 key
    for key in MCUXPRESSO_VERSION MCUXPRESSO_LINUX_X86_64_FILE MCUXPRESSO_LINUX_X86_64_SHA256 \
               MCUXPRESSO_LINUX_X86_64_SIZE; do
        if [[ -z ${SB_PIN[$key]:-} ]]; then
            die 2 "$file: missing value for $key"
        fi
    done
    if [[ ! ${SB_PIN[MCUXPRESSO_VERSION]} =~ ^[0-9]+(\.[0-9]+)+$ ]]; then
        die 2 "$file: MCUXPRESSO_VERSION is not a version of digits and dots"
    fi
    if [[ ${SB_PIN[MCUXPRESSO_LINUX_X86_64_FILE]} != *"${SB_PIN[MCUXPRESSO_VERSION]}"* ||
          ${SB_PIN[MCUXPRESSO_LINUX_X86_64_FILE]} == */* ]]; then
        die 2 "$file: MCUXPRESSO_LINUX_X86_64_FILE is not a file name with the version ${SB_PIN[MCUXPRESSO_VERSION]}"
    fi
    if [[ ! ${SB_PIN[MCUXPRESSO_LINUX_X86_64_SHA256]} =~ ^[0-9a-f]{64}$ ]]; then
        die 2 "$file: MCUXPRESSO_LINUX_X86_64_SHA256 is not a SHA-256 (64 lower-case hex digits)"
    fi
    if [[ ! ${SB_PIN[MCUXPRESSO_LINUX_X86_64_SIZE]} =~ ^[1-9][0-9]*$ ]]; then
        die 2 "$file: MCUXPRESSO_LINUX_X86_64_SIZE is not a size in bytes"
    fi
}

# State file: one KEY=VALUE per line, read without executing it
load_state() {
    local line key value
    if [[ ! -f $SB_STATE ]]; then
        return
    fi
    while IFS= read -r line || [[ -n $line ]]; do
        if [[ $line == \#* || $line != *=* ]]; then
            continue
        fi
        key=${line%%=*}
        value=${line#*=}
        if [[ $key == done ]]; then
            SB_DONE+="$value "
        else
            SB_STATE_VALUES[$key]=$value
        fi
    done < "$SB_STATE"
}

save_state() {
    local key step
    if [[ $SB_DRY_RUN == 1 ]]; then
        return
    fi
    {
        printf '# State of selfbus-setup.sh, written %(%Y-%m-%d %H:%M:%S)T. Use --restart to start again.\n' -1
        for key in "${!SB_OPT[@]}"; do
            printf 'option.%s=%s\n' "$key" "${SB_OPT[$key]}"
        done | sort
        for key in "${!SB_STATE_VALUES[@]}"; do
            if [[ $key != option.* ]]; then
                printf '%s=%s\n' "$key" "${SB_STATE_VALUES[$key]}"
            fi
        done | sort
        for step in $SB_DONE; do
            printf 'done=%s\n' "$step"
        done
    } > "$SB_STATE.tmp"
    mv -f -- "$SB_STATE.tmp" "$SB_STATE"
}

step_done() {
    [[ $SB_DONE == *" $1 "* ]]
}

mark_done() {
    if ! step_done "$1"; then
        SB_DONE+="$1 "
    fi
    save_state
}

# Takes the options of an earlier run; an option given now must match it. An empty value was not chosen yet (the IDE
# of a run that stopped before step 5), so the option given now counts. The profile custom was called eigen before;
# a state with that name continues as custom, the URLs and branches in the state stay the same.
merge_state_options() {
    local key stored
    if [[ ${SB_STATE_VALUES[option.profile]:-} == eigen ]]; then
        SB_STATE_VALUES[option.profile]=custom
        say "the earlier run used the profile eigen, now called custom"
    fi
    for key in "${!SB_OPT[@]}"; do
        if [[ -z ${SB_STATE_VALUES[option.$key]:-} ]]; then
            continue
        fi
        stored=${SB_STATE_VALUES[option.$key]}
        if [[ -n ${SB_CLI[$key]:-} && ${SB_OPT[$key]} != "$stored" ]]; then
            die 2 "option $key is '${SB_OPT[$key]}', the earlier run used '$stored'. Use --restart to start again."
        fi
        SB_OPT[$key]=$stored
    done
}

lib_dir() {
    printf '%s\n' "$SB_ROOT/repos/software-arm-lib"
}

# Earlier layout: the library was cloned into the submodule path software-arm-lib of the apps. With a clone there and
# none next to the apps the setup stops and tells how to move it; nothing is moved or removed. With both, it only
# warns that the old clone is not used.
check_old_layout() {
    local old="$SB_APPS_DIR/software-arm-lib" lib
    lib=$(lib_dir)
    if [[ ! -e $old/.git ]]; then
        return
    fi
    if [[ -e $lib ]]; then
        warn "$old is a library clone of the earlier layout and is not used; the library is $lib." \
             "Move or remove the old clone yourself."
        return
    fi
    die 4 "the library is in $old, the submodule path of the earlier layout. It belongs next to the apps now:" \
          "$lib. Nothing changed. Move it (mv \"$old\" \"$lib\") and run the setup again with --restart," \
          "so that the workspace, selfbus-env.sh and the build check take the new path."
}

# True if <url> needs no network (local path or file://)
is_offline_url() {
    is_local_path "$1" || [[ $1 == file://* ]]
}

need_network() {
    [[ ${SB_OPT[profile]} != custom ]] || ! is_offline_url "${SB_OPT[lib_url]}" ||
        ! is_offline_url "${SB_OPT[apps_url]}"
}

parse_args() {
    local key
    while (($# > 0)); do
        case $1 in
            --profile | --lib-url | --lib-branch | --apps-url | --apps-branch | --ide | --stop-after | --probe-target)
                if (($# < 2)); then
                    die 2 "$1 needs a value"
                fi
                if [[ $1 == --stop-after ]]; then
                    SB_STOP_AFTER=$2
                elif [[ $1 == --probe-target ]]; then
                    SB_PROBE_TARGET=$2
                else
                    key=${1#--}
                    key=${key//-/_}
                    SB_OPT[$key]=$2
                    SB_CLI[$key]=1
                fi
                shift 2
                continue
                ;;
            --yes) SB_YES=1 ;;
            --allow-sudo) SB_ALLOW_SUDO=1 ;;
            --force-distro) SB_OPT[force_distro]=1; SB_CLI[force_distro]=1 ;;
            --with-host-tests) SB_OPT[with_host_tests]=1; SB_CLI[with_host_tests]=1 ;;
            --no-download) SB_OPT[no_download]=1; SB_CLI[no_download]=1 ;;
            --no-rp) SB_OPT[no_rp]=1; SB_CLI[no_rp]=1 ;;
            --no-debug) SB_OPT[no_debug]=1; SB_CLI[no_debug]=1 ;;
            --dry-run) SB_DRY_RUN=1 ;;
            --probe-check) SB_PROBE_CHECK=1 ;;
            --restart) SB_RESTART=1 ;;
            --resume) SB_RESUME=1 ;;
            --help | -h)
                usage
                exit 0
                ;;
            *)
                usage >&2
                die 2 "unknown option $1"
                ;;
        esac
        shift
    done
    if [[ -n ${SB_OPT[profile]} && -z ${SB_PROFILE_TEXT[${SB_OPT[profile]}]+set} ]]; then
        die 2 "unknown profile '${SB_OPT[profile]}', choose one of: ${SB_PROFILES[*]}"
    fi
    for key in lib_url lib_branch apps_url apps_branch; do
        if [[ -n ${SB_CLI[$key]:-} ]]; then
            if [[ -z ${SB_OPT[profile]} ]]; then
                SB_OPT[profile]=custom
                SB_CLI[profile]=1
            elif [[ ${SB_OPT[profile]} != custom ]]; then
                die 2 "--${key//_/-} is only used with --profile custom"
            fi
        fi
    done
    for key in lib_url apps_url; do
        if [[ -n ${SB_OPT[$key]} ]] && is_local_path "${SB_OPT[$key]}" && [[ ${SB_OPT[$key]} != /* ]]; then
            SB_OPT[$key]="$SB_START_DIR/${SB_OPT[$key]}"
        fi
    done
    if [[ -n ${SB_OPT[ide]} ]]; then
        check_ide_choice "${SB_OPT[ide]}"
    fi
    if [[ -n $SB_STOP_AFTER && ! $SB_STOP_AFTER =~ ^([0-7]|4b)$ ]]; then
        die 2 "--stop-after needs a step 0 to 7 or 4b"
    fi
    if [[ -n $SB_PROBE_TARGET ]]; then
        if [[ $SB_PROBE_CHECK == 0 ]]; then
            die 2 "--probe-target is only used with --probe-check"
        fi
        if [[ -z ${SB_PROBE_CFG[$SB_PROBE_TARGET]+set} ]]; then
            die 2 "unknown probe target '$SB_PROBE_TARGET', choose one of: ${SB_PROBE_TARGETS[*]}"
        fi
    fi
}

# The target of the probe check: --probe-target, else the one of the earlier check in the state, else rp2350. It goes
# to the state, so that a run again checks the same target.
choose_probe_target() {
    if [[ $SB_PROBE_CHECK == 0 ]]; then
        return
    fi
    if [[ -z $SB_PROBE_TARGET ]]; then
        SB_PROBE_TARGET=${SB_STATE_VALUES[probe.target]:-rp2350}
        if [[ -z ${SB_PROBE_CFG[$SB_PROBE_TARGET]+set} ]]; then
            die 2 "unknown probe target '$SB_PROBE_TARGET' in $SB_STATE; use --probe-target"
        fi
    fi
    SB_STATE_VALUES[probe.target]=$SB_PROBE_TARGET
    say "probe check target: $SB_PROBE_TARGET (openocd/${SB_PROBE_CFG[$SB_PROBE_TARGET]})"
}

# Stops if there is less free space than the setup with <ide> needs, warns if little is left for more builds. A dry
# run writes only setup.log, so it only warns.
check_free_space() {
    local ide=$1 free text
    free=$(free_kb)
    if ((free < SB_MIN_FREE_GB[$ide] * 1024 * 1024)); then
        text="only $((free / 1024 / 1024)) GB free in $SB_ROOT, ${SB_MIN_FREE_GB[$ide]} GB are needed"
        if [[ $SB_DRY_RUN == 1 ]]; then
            warn "$text (${SB_SETUP_SIZE[$ide]}); the setup would stop here"
            return
        fi
        die 2 "$text (${SB_SETUP_SIZE[$ide]})"
    fi
    say "free space: $((free / 1024 / 1024)) GB, ${SB_MIN_FREE_GB[$ide]} GB needed ${SB_IDE_WITH[$ide]}"
    if ((free < SB_WARN_FREE_GB[$ide] * 1024 * 1024)); then
        warn "less than ${SB_WARN_FREE_GB[$ide]} GB free: enough for this setup (${SB_SETUP_SIZE[$ide]})," \
             "but little room for more builds"
    fi
}

# The MCUXpresso IDE goes to /usr/local, maybe another file system: stops if it has less than
# SB_MCUXPRESSO_MIN_FREE_GB free; a dry run only warns
check_mcuxpresso_space() {
    local dir free text
    dir=$(mcuxpresso_prefix)
    if [[ -n ${SB_SETUP_FAKE_USR_LOCAL_FREE_KB:-} ]]; then
        free=$SB_SETUP_FAKE_USR_LOCAL_FREE_KB
    else
        free=$(free_kb_in "$dir")
    fi
    if ((free < SB_MCUXPRESSO_MIN_FREE_GB * 1024 * 1024)); then
        text="only $((free / 1024 / 1024)) GB free in $dir, the MCUXpresso IDE needs"
        text+=" $SB_MCUXPRESSO_MIN_FREE_GB GB there"
        if [[ $SB_DRY_RUN == 1 ]]; then
            warn "$text; the setup would stop here"
            return
        fi
        die 2 "$text"
    fi
    say "free space in $dir: $((free / 1024 / 1024)) GB, $SB_MCUXPRESSO_MIN_FREE_GB GB needed for the MCUXpresso IDE"
}

# NXP supports the MCUXpresso IDE on Ubuntu 22.04 and 24.04 LTS only: on any other distribution (Debian 12, Ubuntu
# 26.04, ...) continue only after a yes (without an answer it stops)
check_mcuxpresso_distro() {
    read_os_release
    if [[ $SB_OS_ID == ubuntu && ( $SB_OS_VERSION == 22.04 || $SB_OS_VERSION == 24.04 ) ]]; then
        return
    fi
    warn "the MCUXpresso IDE is not supported by NXP on $SB_OS_NAME (only Ubuntu 22.04 and 24.04 LTS); its" \
         "installer or its toolchain may not work"
    if ! confirm "Continue with the MCUXpresso IDE on $SB_OS_NAME?" n; then
        die 2 "stopped: the MCUXpresso IDE is not supported by NXP on $SB_OS_NAME (--ide vscode, clion or none" \
              "work there)"
    fi
}

# Step 0: distribution, architecture, free space, network, tools
step_0() {
    local arch free tool missing=()
    if ((BASH_VERSINFO[0] < 5)); then
        die 2 "Bash $BASH_VERSION is too old, Bash 5 or newer is needed"
    fi
    read_os_release
    if distro_supported; then
        say "$SB_OS_NAME: supported"
    else
        warn "$SB_OS_NAME is not tested, only Ubuntu 24.04, Ubuntu 26.04 and Debian 12 are"
        if [[ ${SB_OPT[force_distro]} == 1 ]]; then
            say "continuing because of --force-distro"
        elif confirm "Continue on a distribution that is not tested?" n; then
            SB_OPT[force_distro]=1
        else
            die 2 "stopped on a distribution that is not tested (--force-distro continues anyway)"
        fi
    fi
    arch=$(host_arch)
    if [[ $arch != x86_64 ]]; then
        die 2 "architecture $arch is not supported: script/build-lpc.cmake has no pinned Arm GNU Toolchain and Ninja" \
              "downloads for it, only for x86_64"
    fi
    say "architecture $arch: supported"
    # An IDE that step 5 asks for is counted as the default
    check_free_space "${SB_OPT[ide]:-$SB_DEFAULT_IDE}"
    if [[ ${SB_OPT[ide]} == mcuxpresso ]]; then
        check_mcuxpresso_distro
        check_mcuxpresso_space
    fi
    if net_ok; then
        say "network: github.com reachable"
    elif need_network; then
        die 2 "github.com is not reachable (curl --head https://github.com failed); check the network or proxy"
    else
        warn "github.com is not reachable; the local repositories of the profile custom do not need it"
    fi
    for tool in "${SB_TOOLS[@]}"; do
        if ! command -v "$tool" > /dev/null 2>&1; then
            missing+=("$tool")
        fi
    done
    if ((${#missing[@]} > 0)); then
        warn "missing tools: ${missing[*]} (step 2 offers the packages)"
    else
        say "tools: ${SB_TOOLS[*]} found"
    fi
}

# Step 1: profile
step_1() {
    local name key
    if [[ -z ${SB_OPT[profile]} ]]; then
        if [[ $SB_YES == 0 ]]; then
            say "profiles:"
            for name in "${SB_PROFILES[@]}"; do
                printf '  %-10s %s\n' "$name" "${SB_PROFILE_TEXT[$name]}"
            done
        fi
        ask "Profile" "$SB_DEFAULT_PROFILE"
        if [[ -z ${SB_PROFILE_TEXT[$SB_ANSWER]+set} ]]; then
            die 2 "unknown profile '$SB_ANSWER', choose one of: ${SB_PROFILES[*]}"
        fi
        SB_OPT[profile]=$SB_ANSWER
    fi
    name=${SB_OPT[profile]}
    if [[ $name == custom ]]; then
        for key in lib_url lib_branch apps_url apps_branch; do
            if [[ -z ${SB_OPT[$key]} ]]; then
                if [[ $SB_YES == 1 ]]; then
                    die 2 "the profile custom needs --${key//_/-}"
                fi
                ask "${key//_/ }" ""
                if [[ -z $SB_ANSWER ]]; then
                    die 2 "the profile custom needs a ${key//_/ }"
                fi
                SB_OPT[$key]=$SB_ANSWER
            fi
        done
    else
        SB_OPT[lib_url]=${SB_PROFILE_LIB_URL[$name]}
        SB_OPT[lib_branch]=${SB_PROFILE_LIB_BRANCH[$name]}
        SB_OPT[apps_url]=${SB_PROFILE_APPS_URL[$name]}
        SB_OPT[apps_branch]=${SB_PROFILE_APPS_BRANCH[$name]}
    fi
    if [[ $name == selfbus || $name == darthyson ]]; then
        warn "the profile $name may not contain script/build-lpc.cmake yet; step 7 then reports it as FAIL"
        warn "the apps of the profile $name still use the submodule layout: their IDE projects and CMake do not" \
             "find the library in repos/software-arm-lib, so the apps are to look at only"
    fi
    # The libraries of the profiles selfbus and darthyson may not have the pins of the Pico SDK, picotool, OpenOCD and
    # the IDEs yet; the library of the profile forks has them
    if [[ ( $name == selfbus || $name == darthyson ) && ( ${SB_OPT[no_rp]} == 0 || ${SB_OPT[no_debug]} == 0 ) ]]; then
        warn "the library of the profile $name may not have the Pico SDK, picotool and OpenOCD pins in" \
             "script/tool-pins.txt yet; step 4 or 6 then stops. --no-rp and --no-debug set up the LPC11xx part only"
    fi
    if [[ ( $name == selfbus || $name == darthyson ) && ${SB_OPT[ide]} != none ]]; then
        warn "the library of the profile $name may not have the IDE pins in script/tool-pins.txt yet; step 5 then" \
             "stops, --ide none leaves the IDE out"
    fi
    say "profile $name"
    say "  lib:  ${SB_OPT[lib_url]} (${SB_OPT[lib_branch]})"
    say "  apps: ${SB_OPT[apps_url]} (${SB_OPT[apps_branch]})"
}

# Step 2: system packages
step_2() {
    local pkg version candidate hint="" missing=() missing_optional=() all=() packages=("${SB_PACKAGES[@]}") optional=()
    # A host compiler for the host tests and for building picotool
    if [[ ${SB_OPT[with_host_tests]} == 1 || ${SB_OPT[no_rp]} == 0 ]]; then
        packages+=(build-essential)
    fi
    if [[ ${SB_OPT[no_rp]} == 0 ]]; then
        optional=("${SB_PACKAGES_USB[@]}")
    fi
    version=$(system_cmake_version)
    if [[ -n $version ]] && version_ge "$version" "$SB_MIN_CMAKE"; then
        say "system CMake $version is used"
    else
        candidate=$(apt_cmake_version)
        if [[ -n $candidate ]] && version_ge "$candidate" "$SB_MIN_CMAKE"; then
            packages+=(cmake)
            say "system CMake ${version:-none} is too old or missing, the package cmake $candidate is enough"
        else
            say "system CMake ${version:-none} is older than $SB_MIN_CMAKE, step 4 downloads CMake" \
                "(package: ${candidate:-unknown})"
        fi
    fi
    for pkg in "${packages[@]}"; do
        if ! package_installed "$pkg"; then
            missing+=("$pkg")
        fi
    done
    for pkg in "${optional[@]}"; do
        if ! package_installed "$pkg"; then
            missing_optional+=("$pkg")
        fi
    done
    all=("${missing[@]}" "${missing_optional[@]}")
    if ((${#all[@]} == 0)); then
        say "all packages installed: ${packages[*]} ${optional[*]}"
        return
    fi
    if ((${#missing[@]} > 0)); then
        say "missing packages: ${missing[*]}"
    fi
    if ((${#missing_optional[@]} > 0)); then
        say "missing optional packages: ${missing_optional[*]} (without them picotool has no USB)"
    fi
    if [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: offer sudo apt-get install -y ${all[*]}"
        return
    fi
    if command -v sudo > /dev/null 2>&1 && command -v apt-get > /dev/null 2>&1; then
        if { [[ $SB_YES == 1 && $SB_ALLOW_SUDO == 1 ]]; } ||
           { [[ $SB_YES == 0 ]] && confirm "Install them with sudo apt-get install -y ${all[*]}?" y; }; then
            # One broken source (often file:///cdrom from the installation) fails the update, but the others may
            # still have the packages; the script does not change the sources
            if ! run_logged sudo apt-get update; then
                hint="; a package source is not reachable, see setup.log and /etc/apt/sources.list*"
                warn "sudo apt-get update failed${hint}; trying the install anyway"
            fi
            run_logged sudo apt-get install -y -- "${all[@]}" || die 3 "sudo apt-get install failed${hint}"
            return
        fi
    fi
    if ((${#missing[@]} == 0)); then
        say "continuing without the optional packages"
        return
    fi
    say "install them and start this script again:"
    say "  sudo apt-get install -y ${all[*]}"
    exit 3
}

# Clones <url> <branch> to <dir>, or checks that an existing clone has this origin and branch
clone_or_check() {
    local what=$1 url=$2 branch=$3 dir=$4 origin current
    if [[ -e $dir/.git ]]; then
        origin=$(git -C "$dir" remote get-url origin 2>/dev/null) || origin="(none)"
        current=$(git -C "$dir" symbolic-ref -q --short HEAD 2>/dev/null) || current="(detached)"
        if ! same_url "$origin" "$url" || [[ $current != "$branch" ]]; then
            die 4 "$what: $dir exists with origin $origin and branch $current, expected $url and $branch." \
                  "Nothing changed; move the folder away or choose the matching profile."
        fi
        say "$what: existing clone kept ($dir, $branch)"
        return
    fi
    if [[ -d $dir && -n "$(ls -A -- "$dir")" ]]; then
        die 4 "$what: $dir exists and is not empty, nothing changed"
    fi
    if [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: git clone --branch $branch $url $dir"
        return
    fi
    say "$what: cloning $url ($branch)"
    run_logged git clone --branch "$branch" -- "$url" "$dir" || die 4 "$what: git clone of $url ($branch) failed"
}

# Step 3: repositories
step_3() {
    local lib
    lib=$(lib_dir)
    if [[ $SB_DRY_RUN == 0 ]]; then
        mkdir -p -- "$SB_ROOT/repos"
    fi
    clone_or_check apps "${SB_OPT[apps_url]}" "${SB_OPT[apps_branch]}" "$SB_APPS_DIR"
    # The library next to the apps (repos/software-arm-lib), where cmake/sblib_repo.cmake of the apps looks for it
    clone_or_check lib "${SB_OPT[lib_url]}" "${SB_OPT[lib_branch]}" "$lib"
    if [[ $SB_DRY_RUN == 1 ]]; then
        return
    fi
    SB_STATE_VALUES[hash.apps]=$(git -C "$SB_APPS_DIR" rev-parse HEAD)
    SB_STATE_VALUES[hash.lib]=$(git -C "$lib" rev-parse HEAD)
    say "apps ${SB_STATE_VALUES[hash.apps]} (${SB_OPT[apps_branch]})"
    say "lib  ${SB_STATE_VALUES[hash.lib]} (${SB_OPT[lib_branch]})"
}

# Downloads <url> to downloads/<file> and checks its SHA-256; a wrong hash removes the file. <file-allowed> is "file"
# only when a test hook gives the URL.
download_checked() {
    local url=$1 file=$2 sha256=$3 actual proto="=https"
    # Only HTTPS, also after redirects; file:// only for the test hooks
    if [[ ${4:-} == file ]]; then
        proto="=https,file"
    fi
    mkdir -p -- "$SB_DOWNLOADS"
    if [[ -f $SB_DOWNLOADS/$file ]]; then
        actual=$(sha256sum -- "$SB_DOWNLOADS/$file")
        if [[ ${actual%% *} == "$sha256" ]]; then
            say "$file already downloaded"
            return
        fi
        rm -f -- "$SB_DOWNLOADS/$file"
    fi
    # Below 10 KB/s for 60 s or a connection attempt over 30 s ends as a timeout, which --retry repeats
    local stall=${SB_SETUP_FAKE_DOWNLOAD_TIMEOUT:-60} connect=${SB_SETUP_FAKE_DOWNLOAD_TIMEOUT:-30}
    say "downloading $url"
    if ! run_logged curl --proto "$proto" --proto-redir =https --fail --location --silent --show-error \
         --speed-limit 10240 --speed-time "$stall" --connect-timeout "$connect" --retry 2 \
         --output "$SB_DOWNLOADS/$file.part" -- "$url"; then
        rm -f -- "$SB_DOWNLOADS/$file.part"
        die 2 "download of $url failed (the connection may be too slow or broken)"
    fi
    actual=$(sha256sum -- "$SB_DOWNLOADS/$file.part")
    if [[ ${actual%% *} != "$sha256" ]]; then
        rm -f -- "$SB_DOWNLOADS/$file.part"
        die 2 "SHA-256 of $file is ${actual%% *}, expected $sha256. Nothing extracted."
    fi
    mv -f -- "$SB_DOWNLOADS/$file.part" "$SB_DOWNLOADS/$file"
}

# Extracts downloads/<file> (tar.gz) and moves its only top folder, which must contain <probe>, to <target>
extract_tool() {
    local file=$1 probe=$2 target=$3 tmp="$SB_TOOLS_DIR/.extract" top
    rm -rf -- "$tmp"
    mkdir -p -- "$tmp"
    run_logged tar -xzf "$SB_DOWNLOADS/$file" -C "$tmp" || die 2 "extracting $file failed"
    top=("$tmp"/*/"$probe")
    if ((${#top[@]} != 1)) || [[ ! -x ${top[0]} ]]; then
        die 2 "$file does not contain exactly one */$probe"
    fi
    rm -rf -- "$target"
    mv -- "${top[0]%/"$probe"}" "$target"
    rm -rf -- "$tmp"
}

# Step 4: tools. Arm GNU and Ninja come with build-lpc.cmake in step 7, here CMake, the Pico SDK and picotool
step_4() {
    local lib pins version url file target gcc
    lib=$(lib_dir)
    pins="$lib/script/tool-pins.txt"
    version=$(system_cmake_version)
    if [[ -n $version ]] && version_ge "$version" "$SB_MIN_CMAKE"; then
        SB_STATE_VALUES[tool.cmake]=$(command -v cmake || printf 'cmake')
        say "CMake $version from the system"
    elif [[ ${SB_OPT[no_download]} == 1 ]]; then
        die 2 "CMake ${version:-none} is older than $SB_MIN_CMAKE and --no-download is set"
    elif [[ $SB_DRY_RUN == 1 && ! -f $pins ]]; then
        say "plan: download the CMake pinned in script/tool-pins.txt of the library to tools/"
    elif [[ ! -f $pins ]]; then
        die 2 "CMake ${version:-none} is older than $SB_MIN_CMAKE and the library has no script/tool-pins.txt" \
              "with a CMake pin; install CMake $SB_MIN_CMAKE or newer"
    else
        read_pins "$pins"
        check_download_pins "$pins" CMAKE
        target="$SB_TOOLS_DIR/cmake-${SB_PIN[CMAKE_VERSION]}"
        file=${SB_PIN[CMAKE_LINUX_X86_64_FILE]}
        url="${SB_SETUP_FAKE_CMAKE_BASE_URL:-${SB_PIN[CMAKE_BASE_URL]}}/$file"
        if [[ $SB_DRY_RUN == 1 ]]; then
            say "plan: download $url (SHA-256 ${SB_PIN[CMAKE_LINUX_X86_64_SHA256]}) and extract it to $target"
        elif [[ -x $target/bin/cmake ]]; then
            say "CMake ${SB_PIN[CMAKE_VERSION]} already in $target"
        else
            download_checked "$url" "$file" "${SB_PIN[CMAKE_LINUX_X86_64_SHA256]}" \
                             "${SB_SETUP_FAKE_CMAKE_BASE_URL:+file}"
            extract_tool "$file" bin/cmake "$target"
            say "CMake ${SB_PIN[CMAKE_VERSION]} extracted to $target"
        fi
        SB_STATE_VALUES[tool.cmake]="$target/bin/cmake"
    fi
    gcc=$(command -v arm-none-eabi-gcc 2>/dev/null) || true
    if [[ -n $gcc ]]; then
        say "note: $gcc is not used, the build check takes Arm GNU from <lib>/.toolchain/ for comparable images"
    fi
    if [[ -n ${ARM_TOOLCHAIN_PATH:-} ]]; then
        say "note: ARM_TOOLCHAIN_PATH=$ARM_TOOLCHAIN_PATH is not used by the build check"
    fi
    if [[ ${SB_OPT[no_rp]} == 1 ]]; then
        say "Pico SDK and picotool: skipped (--no-rp)"
        return
    fi
    if [[ ! -f $pins ]]; then
        if [[ $SB_DRY_RUN == 1 ]]; then
            say "plan: clone the Pico SDK and build picotool as pinned in script/tool-pins.txt of the library"
            return
        fi
        die 2 "the library has no script/tool-pins.txt with the Pico SDK and picotool pins (--no-rp skips them)"
    fi
    read_pins "$pins"
    setup_pico_sdk "$pins"
    if [[ $SB_STOP_AFTER == 4b ]]; then
        say "stopped after step 4b (--stop-after)"
        exit 0
    fi
    setup_picotool "$pins" "${SB_STATE_VALUES[tool.cmake]:-cmake}"
}

# Clones the tag <tag> of <url> to <dir> without submodules and checks that it is <commit>; otherwise <dir> is removed.
# Only HTTPS, a local path only for the test hooks (<file-allowed> = "file").
clone_pinned() {
    local what=$1 url=$2 tag=$3 commit=$4 dir=$5 actual
    local -a protocols=(-c protocol.allow=never -c protocol.https.allow=always)
    if [[ ${6:-} == file ]]; then
        protocols+=(-c protocol.file.allow=always)
    fi
    if ! run_logged git "${protocols[@]}" clone --quiet --depth 1 --branch "$tag" --no-recurse-submodules -- \
         "$url" "$dir"; then
        rm -rf -- "$dir"
        die 2 "$what: git clone of $url ($tag) failed"
    fi
    actual=$(git -C "$dir" rev-parse HEAD)
    if [[ $actual != "$commit" ]]; then
        rm -rf -- "$dir"
        die 2 "$what: tag $tag of $url is commit $actual, expected $commit. Nothing kept."
    fi
}

# Step 4b: Pico SDK at the pinned tag, without submodules, commit checked against the pin
setup_pico_sdk() {
    local pins=$1 dir part url tag commit actual
    check_git_pins "$pins" PICO_SDK
    tag=${SB_PIN[PICO_SDK_VERSION]}
    commit=${SB_PIN[PICO_SDK_COMMIT]}
    dir="$SB_TOOLS_DIR/pico-sdk-$tag"
    url=${SB_SETUP_FAKE_PICO_SDK_GIT_URL:-${SB_PIN[PICO_SDK_GIT_URL]}}
    if [[ -e $dir/.git ]]; then
        actual=$(git -C "$dir" rev-parse HEAD 2>/dev/null) || actual="(none)"
        if [[ $actual != "$commit" ]]; then
            die 2 "Pico SDK: $dir is at commit $actual, expected $commit. Nothing changed; move the folder away."
        fi
        say "Pico SDK $tag already in $dir"
    elif [[ -e $dir ]]; then
        die 2 "Pico SDK: $dir exists and is no Git clone, nothing changed"
    elif [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: git clone --depth 1 --branch $tag $url $dir (without submodules), check commit $commit"
        return
    else
        # Clone to <dir>.part and rename it only after the commit check, so that an interrupted clone (Ctrl+C,
        # network) is not taken for the SDK; the next run removes the old .part
        part="$SB_TOOLS_DIR/.pico-sdk-$tag.part"
        mkdir -p -- "$SB_TOOLS_DIR"
        rm -rf -- "$part"
        say "Pico SDK: cloning $url ($tag) without submodules"
        clone_pinned "Pico SDK" "$url" "$tag" "$commit" "$part" "${SB_SETUP_FAKE_PICO_SDK_GIT_URL:+file}"
        mv -- "$part" "$dir"
        say "Pico SDK $tag in $dir, commit $commit checked"
    fi
    SB_STATE_VALUES[tool.pico_sdk]=$dir
    SB_STATE_VALUES[hash.pico_sdk]=$commit
}

# Ninja to build picotool in SB_NINJA: the one in PATH, otherwise the pinned download in tools/ninja-<version>/
find_ninja() {
    local pins=$1 dir file url
    SB_NINJA=$(command -v ninja 2>/dev/null) || SB_NINJA=""
    if [[ -n $SB_NINJA ]]; then
        say "Ninja $SB_NINJA"
        return
    fi
    check_download_pins "$pins" NINJA
    dir="$SB_TOOLS_DIR/ninja-${SB_PIN[NINJA_VERSION]}"
    SB_NINJA="$dir/ninja"
    if [[ -x $SB_NINJA ]]; then
        say "Ninja ${SB_PIN[NINJA_VERSION]} already in $dir"
        return
    fi
    file=${SB_PIN[NINJA_LINUX_X86_64_FILE]}
    url="${SB_SETUP_FAKE_NINJA_BASE_URL:-${SB_PIN[NINJA_BASE_URL]}}/$file"
    download_checked "$url" "$file" "${SB_PIN[NINJA_LINUX_X86_64_SHA256]}" "${SB_SETUP_FAKE_NINJA_BASE_URL:+file}"
    mkdir -p -- "$dir"
    run_logged unzip -q -o "$SB_DOWNLOADS/$file" -d "$dir" || die 2 "extracting $file failed"
    if [[ ! -x $SB_NINJA ]]; then
        die 2 "$file contains no ninja"
    fi
    say "Ninja ${SB_PIN[NINJA_VERSION]} extracted to $dir"
}

# Directory of picotoolConfig.cmake below <prefix>, empty if there is none
picotool_config_dir() {
    local found=""
    if [[ -d $1 ]]; then
        found=$(find "$1" -name picotoolConfig.cmake -print -quit)
    fi
    if [[ -n $found ]]; then
        dirname -- "$found"
    fi
}

# Step 4c: picotool from the pinned tag, built with the Pico SDK and installed to tools/picotool-<version>/. With USB
# only if libusb-1.0-0-dev and pkg-config are installed; without USB it serves the build, flashing goes over the probe.
setup_picotool() {
    local pins=$1 cmake=$2 prefix url tag commit src build config path usb=yes
    local -a args
    check_git_pins "$pins" PICOTOOL
    tag=${SB_PIN[PICOTOOL_VERSION]}
    commit=${SB_PIN[PICOTOOL_COMMIT]}
    prefix="$SB_TOOLS_DIR/picotool-$tag"
    url=${SB_SETUP_FAKE_PICOTOOL_GIT_URL:-${SB_PIN[PICOTOOL_GIT_URL]}}
    if ! package_installed libusb-1.0-0-dev || ! package_installed pkg-config; then
        usb=no
    fi
    config=$(picotool_config_dir "$prefix")
    if [[ -n $config ]]; then
        usb=${SB_STATE_VALUES[picotool.usb]:-$usb}
        say "picotool $tag already in $prefix"
    elif [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: build picotool $tag from $url (commit $commit, USB: $usb) with the Pico SDK, install it to $prefix"
        return
    else
        find_ninja "$pins"
        src="$SB_TOOLS_DIR/.picotool-src"
        build="$SB_TOOLS_DIR/.picotool-build"
        rm -rf -- "$src" "$build"
        say "picotool: cloning $url ($tag)"
        clone_pinned picotool "$url" "$tag" "$commit" "$src" "${SB_SETUP_FAKE_PICOTOOL_GIT_URL:+file}"
        args=(-S "$src" -B "$build" -G Ninja "-DCMAKE_MAKE_PROGRAM=$SB_NINJA"
              "-DPICO_SDK_PATH=${SB_STATE_VALUES[tool.pico_sdk]}" -DCMAKE_BUILD_TYPE=Release
              "-DCMAKE_INSTALL_PREFIX=$prefix")
        if [[ $usb == no ]]; then
            args+=(-DPICOTOOL_NO_LIBUSB=1)
        fi
        say "picotool: cmake ${args[*]}"
        # picotool builds helper programs as external projects with the same generator but without
        # CMAKE_MAKE_PROGRAM, so they look for ninja in PATH
        path="$(dirname -- "$SB_NINJA"):$PATH"
        if ! run_logged env PATH="$path" "$cmake" "${args[@]}" ||
           ! run_logged env PATH="$path" "$cmake" --build "$build" ||
           ! run_logged env PATH="$path" "$cmake" --install "$build"; then
            die 2 "picotool: build failed, see setup.log (needs a host compiler from build-essential and Ninja)"
        fi
        rm -rf -- "$src" "$build"
        config=$(picotool_config_dir "$prefix")
        if [[ -z $config ]]; then
            die 2 "picotool: no picotoolConfig.cmake in $prefix after the install"
        fi
        say "picotool $tag installed to $prefix (commit $commit)"
    fi
    if [[ $usb == no ]]; then
        warn "picotool without USB (libusb-1.0-0-dev or pkg-config missing): no USB: flash over the debug probe"
    fi
    SB_STATE_VALUES[tool.picotool_dir]=$config
    SB_STATE_VALUES[picotool.usb]=$usb
    SB_STATE_VALUES[hash.picotool]=$commit
}

# Stops unless <ide> is one of SB_IDES
check_ide_choice() {
    case $1 in
        none | vscode | clion | mcuxpresso) ;;
        *) die 2 "unknown IDE '$1', choose one of: ${SB_IDES[*]}" ;;
    esac
}

# The MCUXpresso IDE needs the developer: the download with an NXP account, sudo and the license of the installer
check_mcuxpresso_not_yes() {
    if [[ $SB_YES == 1 && ${SB_OPT[ide]} == mcuxpresso ]]; then
        die 2 "--ide mcuxpresso does not work with --yes: the download needs your NXP account, the installer sudo and" \
              "your answer to its license; start without --yes"
    fi
}

# Step 5 (VS Code): the pinned tarball in tools/vscode-<version>/ in portable mode (its folder data/ keeps settings and
# extensions in the setup folder) and the pinned extensions from their VSIX files, dependencies first. Without a pin
# nothing comes from the Marketplace: the dependencies are installed before, and the settings switch updates off.
setup_vscode() {
    local pins=$1 target file url name id version installed settings missing sep="" i
    local -a values
    check_vscode_pins "$pins"
    target="$SB_TOOLS_DIR/vscode-${SB_PIN[VSCODE_VERSION]}"
    file=${SB_PIN[VSCODE_LINUX_X86_64_FILE]}
    url="${SB_SETUP_FAKE_VSCODE_BASE_URL:-${SB_PIN[VSCODE_BASE_URL]}}/$file"
    if [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: download $url (SHA-256 ${SB_PIN[VSCODE_LINUX_X86_64_SHA256]}) and extract it to $target," \
            "portable mode (data/ in that folder)"
        for name in "${SB_VSCODE_EXTENSIONS[@]}"; do
            say "plan: code --install-extension ${SB_PIN[VSCODE_EXT_${name}_LINUX_X86_64_FILE]}" \
                "(${SB_PIN[VSCODE_EXT_${name}_ID]} ${SB_PIN[VSCODE_EXT_${name}_VERSION]}, SHA-256 checked)"
        done
        return
    fi
    if [[ -x $target/bin/code ]]; then
        say "VS Code ${SB_PIN[VSCODE_VERSION]} already in $target"
    else
        download_checked "$url" "$file" "${SB_PIN[VSCODE_LINUX_X86_64_SHA256]}" "${SB_SETUP_FAKE_VSCODE_BASE_URL:+file}"
        extract_tool "$file" bin/code "$target"
        # The archive is not needed again: the next run finds VS Code in tools/
        rm -f -- "$SB_DOWNLOADS/$file"
        say "VS Code ${SB_PIN[VSCODE_VERSION]} extracted to $target, downloads/$file removed"
    fi
    settings="$target/data/user-data/User/settings.json"
    mkdir -p -- "$target/data/extensions" "${settings%/*}"
    # Name and JSON value in pairs. No updates, no telemetry; no kit scan of CMake Tools, the presets need no kits (the
    # scan writes the compilers it finds to ~/.local/share/CMakeTools, outside the portable VS Code). No
    # recommendations: for C++ files VS Code offers the C/C++ Extension Pack, one click installs extensions that are
    # not pinned. The C/C++ extension keeps its IntelliSense cache and the browse database of each folder in data/
    # (not in ~/.cache/vscode-cpptools); no chat and AI features, so VS Code starts no Copilot runtime. The values are
    # in the format of VS Code 1.148, which would otherwise rewrite them at the first start (false to "off").
    values=("update.mode" '"none"' "extensions.autoUpdate" '"off"' "extensions.autoCheckUpdates" false
            "extensions.ignoreRecommendations" true "telemetry.telemetryLevel" '"off"'
            "cmake.enableAutomaticKitScan" false
            "C_Cpp.intelliSenseCachePath" "$(json_string "$target/data/cpptools")"
            "C_Cpp.default.browse.databaseFilename"
            "$(json_string "$target/data/cpptools/browse/\${workspaceFolderBasename}.browse.vc.db")"
            "chat.disableAIFeatures" true)
    if [[ ! -f $settings ]]; then
        {
            printf '{'
            for ((i = 0; i < ${#values[@]}; i += 2)); do
                printf '%s\n    "%s": %s' "$sep" "${values[i]}" "${values[i + 1]}"
                sep=","
            done
            printf '\n}\n'
        } > "$settings"
        SB_STATE_VALUES[ide.settings_missing]=""
    else
        # The file is the developer's now and stays as it is (merging JSON with comments in Bash could break it);
        # only the keys of the setup that it lacks are named
        missing=""
        for ((i = 0; i < ${#values[@]}; i += 2)); do
            if ! grep -qF -- "\"${values[i]}\"" "$settings"; then
                missing+="${missing:+, }${values[i]}"
            fi
        done
        SB_STATE_VALUES[ide.settings_missing]=$missing
        if [[ -n $missing ]]; then
            warn "the existing $settings lacks $missing; delete it and run the setup again with --restart to get them"
        else
            say "existing settings.json kept, it has all keys of the setup"
        fi
    fi
    mkdir -p -- "$target/data/cpptools/browse"
    installed=$("$target/bin/code" --list-extensions --show-versions 2>/dev/null) || installed=""
    for name in "${SB_VSCODE_EXTENSIONS[@]}"; do
        id=${SB_PIN[VSCODE_EXT_${name}_ID]}
        version=${SB_PIN[VSCODE_EXT_${name}_VERSION]}
        if grep -qixF -- "$id@$version" <<< "$installed"; then
            say "extension $id $version already installed"
            continue
        fi
        file=${SB_PIN[VSCODE_EXT_${name}_LINUX_X86_64_FILE]}
        url="${SB_SETUP_FAKE_VSCODE_EXT_BASE_URL:-${SB_PIN[VSCODE_EXT_${name}_BASE_URL]}}/$file"
        download_checked "$url" "$file" "${SB_PIN[VSCODE_EXT_${name}_LINUX_X86_64_SHA256]}" \
                         "${SB_SETUP_FAKE_VSCODE_EXT_BASE_URL:+file}"
        run_logged "$target/bin/code" --install-extension "$SB_DOWNLOADS/$file" ||
            die 2 "VS Code: installing the extension $id $version failed, see setup.log"
        say "extension $id $version installed"
    done
    SB_STATE_VALUES[tool.vscode]=$target
}

# Step 5 (CLion): the pinned tarball in tools/clion-<version>/. The license is up to the developer; nothing is written
# to .idea/ in the repositories, CLion takes the CMake presets of a project.
setup_clion() {
    local pins=$1 target file url
    check_download_pins "$pins" CLION ide
    target="$SB_TOOLS_DIR/clion-${SB_PIN[CLION_VERSION]}"
    file=${SB_PIN[CLION_LINUX_X86_64_FILE]}
    url="${SB_SETUP_FAKE_CLION_BASE_URL:-${SB_PIN[CLION_BASE_URL]}}/$file"
    if [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: download $url (SHA-256 ${SB_PIN[CLION_LINUX_X86_64_SHA256]}) and extract it to $target"
        return
    elif [[ -x $target/bin/clion.sh ]]; then
        say "CLion ${SB_PIN[CLION_VERSION]} already in $target"
    else
        download_checked "$url" "$file" "${SB_PIN[CLION_LINUX_X86_64_SHA256]}" "${SB_SETUP_FAKE_CLION_BASE_URL:+file}"
        extract_tool "$file" bin/clion.sh "$target"
        rm -f -- "$SB_DOWNLOADS/$file"
        say "CLion ${SB_PIN[CLION_VERSION]} extracted to $target, downloads/$file removed"
    fi
    SB_STATE_VALUES[tool.clion]=$target
}

# Step 5 (MCUXpresso): waits until the developer has put <file> into downloads/; Enter looks again, q or no input
# stops (the next run continues here)
wait_for_mcuxpresso() {
    local file=$1 path="$SB_DOWNLOADS/$1"
    mkdir -p -- "$SB_DOWNLOADS"
    if [[ -f $path ]]; then
        return
    fi
    say "the MCUXpresso IDE needs an NXP account for the download, the setup cannot fetch it:"
    say "  1. sign in at $SB_MCUXPRESSO_PAGE and open the downloads of the IDE"
    say "  2. download exactly $file (Linux)"
    say "  3. put it into $SB_DOWNLOADS"
    while [[ ! -f $path ]]; do
        ask "Press Enter when the file is there, q stops" ""
        if [[ $SB_ANSWER_EOF == 1 || ${SB_ANSWER,,} == q ]]; then
            die 2 "stopped while waiting for downloads/$file; put it there and continue with: bash selfbus-setup.sh" \
                  "--resume"
        fi
        if [[ ! -f $path ]]; then
            say "$path not found yet"
        fi
    done
}

# Step 5 (MCUXpresso): size, then SHA-256 of downloads/<file> against the pins; a wrong file stops before anything runs.
# A symbolic link is refused: its target could change after the check.
check_mcuxpresso_file() {
    local file=$1 path="$SB_DOWNLOADS/$1" size actual
    if [[ -L $path ]]; then
        die 2 "downloads/$file is a symbolic link; copy the file itself into $SB_DOWNLOADS and start the script again"
    fi
    size=$(stat -c %s -- "$path")
    if [[ $size != "${SB_PIN[MCUXPRESSO_LINUX_X86_64_SIZE]}" ]]; then
        die 2 "downloads/$file has $size bytes, expected ${SB_PIN[MCUXPRESSO_LINUX_X86_64_SIZE]} (download not" \
              "complete or another file). Nothing run; replace it with the file from NXP and start the script again"
    fi
    actual=$(sha256sum -- "$path")
    actual=${actual%% *}
    if [[ $actual != "${SB_PIN[MCUXPRESSO_LINUX_X86_64_SHA256]}" ]]; then
        die 2 "SHA-256 of downloads/$file is $actual, expected ${SB_PIN[MCUXPRESSO_LINUX_X86_64_SHA256]}. Nothing" \
              "run; replace it with the file from NXP and start the script again"
    fi
    say "downloads/$file: size and SHA-256 match the pins"
}

# Debian package that owns <dir> (dpkg -S), empty if none is known
mcuxpresso_package() {
    local line=""
    if command -v dpkg > /dev/null 2>&1; then
        line=$(dpkg -S -- "$1" 2>/dev/null | head -n 1) || line=""
    fi
    if [[ $line == *": "* ]]; then
        printf '%s\n' "${line%%: *}"
    fi
}

# Packages that NXP's installer adds besides the IDE, installed now (dpkg-query), separated by spaces. The patterns
# follow the names seen on Ubuntu 24.04 with 25.6.136: linkserver_25.6.131, mcu-link_installer_3.160, lpcscrypt, jlink
mcuxpresso_companions() {
    local status name list=""
    if ! command -v dpkg-query > /dev/null 2>&1; then
        return
    fi
    while read -r status name; do
        if [[ $status == ii ]]; then
            list+="${list:+ }$name"
        fi
    done < <(dpkg-query -W -f='${db:Status-Abbrev} ${Package}\n' 'linkserver*' 'mcu-link*' 'lpcscrypt*' 'jlink*' \
                 2>/dev/null || true)
    printf '%s\n' "$list"
}

# Step 5 (MCUXpresso): after one question with all commands, sudo installs the missing libncurses6 and libncursesw6
# and runs the checked installer of NXP in the terminal. The developer accepts the license there, the setup sends no
# input; the output of the installer is not logged, it needs the terminal.
install_mcuxpresso() {
    local file=$1 dir=$2 pkg line status
    local -a packages=() commands=()
    for pkg in libncurses6 libncursesw6; do
        if ! package_installed "$pkg"; then
            packages+=("$pkg")
        fi
    done
    if ((${#packages[@]} > 0)); then
        commands+=("sudo apt-get install -y ${packages[*]}")
    fi
    commands+=("chmod +x $(printf '%q' "$SB_DOWNLOADS/$file")" "cd $(printf '%q' "$SB_DOWNLOADS") && sudo ./$file")
    say "to install the MCUXpresso IDE to $dir the setup runs:"
    for line in "${commands[@]}"; do
        say "  $line"
    done
    say "the installer of NXP then shows its license in this terminal: read it and accept it yourself, the setup" \
        "sends no input. NXP recommends a restart after the installation."
    say "NXP's installer may also install with apt and dpkg: libpython3.8 (from a package source it adds for a" \
        "while), dfu-util, LinkServer, the MCU-Link installer, LPCScrypt and SEGGER J-Link; see the README."
    if ! command -v sudo > /dev/null 2>&1; then
        die 2 "sudo not found: run the commands above yourself, then start the script again"
    fi
    if ! confirm "Run these commands now (sudo)?" n; then
        die 2 "MCUXpresso IDE not installed: run the commands above yourself or answer y, then start the script again"
    fi
    if ((${#packages[@]} > 0)); then
        run_logged sudo apt-get install -y -- "${packages[@]}" || die 3 "sudo apt-get install ${packages[*]} failed"
    fi
    # The file may have changed while the question waited: check it again right before it becomes executable, only
    # the checked file does
    check_mcuxpresso_file "$file"
    chmod +x -- "$SB_DOWNLOADS/$file"
    log_line "> sudo ./$file in $SB_DOWNLOADS (the output stays in the terminal)"
    set +e
    (cd -- "$SB_DOWNLOADS" && sudo "./$file")
    status=$?
    set -e
    log_line "the installer ended with $status"
    if [[ ! -x $dir/ide/mcuxpressoide ]]; then
        die 2 "the installer ended with $status, but $dir/ide/mcuxpressoide is missing (license not accepted or" \
              "installation failed, see its output above); start the script again to try once more"
    fi
}

# Step 5 (MCUXpresso): the pinned installer of NXP; nothing is installed if its folder in /usr/local is there already
setup_mcuxpresso() {
    local pins=$1 version file dir
    check_mcuxpresso_pins "$pins"
    version=${SB_PIN[MCUXPRESSO_VERSION]}
    file=${SB_PIN[MCUXPRESSO_LINUX_X86_64_FILE]}
    dir="$(mcuxpresso_prefix)/mcuxpressoide-$version"
    if [[ $SB_DRY_RUN == 1 ]]; then
        if [[ -e $dir ]]; then
            say "plan: MCUXpresso IDE $version already in $dir, nothing to install"
        else
            say "plan: wait for downloads/$file (download with an NXP account), check its size" \
                "${SB_PIN[MCUXPRESSO_LINUX_X86_64_SIZE]} and SHA-256 ${SB_PIN[MCUXPRESSO_LINUX_X86_64_SHA256]}"
            say "plan: after a question sudo apt-get install libncurses6 libncursesw6 and sudo ./$file, the license" \
                "in the terminal; NXP installs to $dir"
        fi
        return
    fi
    if [[ -e $dir ]]; then
        say "MCUXpresso IDE $version already in $dir, nothing installed"
        SB_STATE_VALUES[mcuxpresso.installed]=${SB_STATE_VALUES[mcuxpresso.installed]:-"before this setup"}
    else
        wait_for_mcuxpresso "$file"
        check_mcuxpresso_file "$file"
        install_mcuxpresso "$file" "$dir"
        SB_STATE_VALUES[mcuxpresso.installed]="by this setup"
        say "MCUXpresso IDE $version installed to $dir"
    fi
    if [[ ! -x $dir/ide/mcuxpressoide ]]; then
        die 2 "$dir has no ide/mcuxpressoide; remove the folder with sudo dpkg -r <package> (dpkg -S $dir) and" \
              "start the script again"
    fi
    SB_STATE_VALUES[tool.mcuxpresso]=$dir
    SB_STATE_VALUES[mcuxpresso.package]=$(mcuxpresso_package "$dir")
    SB_STATE_VALUES[mcuxpresso.companions]=$(mcuxpresso_companions)
    # Checked after the installer: NXP's installer installs libpython3.8 itself where it can
    if package_installed libpython3.8; then
        SB_STATE_VALUES[mcuxpresso.libpython]=""
    else
        SB_STATE_VALUES[mcuxpresso.libpython]="missing"
        warn "libpython3.8 is missing (Ubuntu 24.04 and Debian 12 have none, the installer of NXP did not add it):" \
             "the GDB of the IDE toolchain may not start; the setup does not debug in the IDE"
    fi
}

# The projects of the MCUXpresso workspace in SB_MCUXPRESSO_PROJECTS, folders in the clones: sblib, CMSIS and logging
# of the library, out8-bcu1 of the apps
mcuxpresso_projects() {
    local lib
    lib=$(lib_dir)
    SB_MCUXPRESSO_PROJECTS=("$lib/sblib" "$lib/vendor/CMSIS_CORE_LPC11xx" "$lib/logging"
                            "$SB_APPS_DIR/actuators/outputs/out8-bcu1")
}

# Name of the Eclipse project in <dir>: the first <name> of <dir>/.project
eclipse_project_name() {
    local line re='<name>([^<]+)</name>'
    while IFS= read -r line; do
        if [[ $line =~ $re ]]; then
            printf '%s\n' "${BASH_REMATCH[1]}"
            return
        fi
    done < "$1/.project"
}

# How a headless run with the exit code <status> ended; timeout ends with 124 when the time limit of <seconds> is hit
headless_end() {
    if (($1 == 124)); then
        printf 'hit the time limit of %s s\n' "$2"
    else
        printf 'ended with the exit code %s\n' "$1"
    fi
}

# Runs the IDE headless with the workspace: mcuxpresso_headless <seconds> <argument> ...; the command line program
# ide/mcuxpressoidec if there is one, otherwise ide/mcuxpressoide
mcuxpresso_headless() {
    local seconds=$1 dir=${SB_STATE_VALUES[tool.mcuxpresso]} ide
    shift
    ide="$dir/ide/mcuxpressoidec"
    if [[ ! -x $ide ]]; then
        ide="$dir/ide/mcuxpressoide"
    fi
    run_logged timeout "$seconds" "$ide" -nosplash --launcher.suppressErrors -application \
        org.eclipse.cdt.managedbuilder.core.headlessbuild -data "$SB_ROOT/workspace/mcuxpresso-ws" "$@"
}

# The .cproject of a project of the workspace, relative to its repository (the library or the apps), for messages
mcuxpresso_rewrite_name() {
    local lib
    lib=$(lib_dir)
    case $1 in
        "$lib"/*) printf '%s\n' "${1#"$lib/"}" ;;
        *) printf '%s\n' "${1#"$SB_APPS_DIR/"}" ;;
    esac
}

# Before a headless run: SB_MCUXPRESSO_CLEAN gets the .cproject of each project of the workspace that has no changes
# (git diff against HEAD). The IDE rewrites all of them whenever it ends (import, headless build, closing its window:
# only formatting, &#13; in projectStorage and the line end); a file with changes of the developer is not reset.
# SB_MCUXPRESSO_OWN gets those files as <repository>:<path>, the repository is lib or apps (for the list of 7j).
mcuxpresso_note_clean() {
    local project file lib
    lib=$(lib_dir)
    mcuxpresso_projects
    SB_MCUXPRESSO_CLEAN=()
    SB_MCUXPRESSO_OWN=()
    for project in "${SB_MCUXPRESSO_PROJECTS[@]}"; do
        file="$project/.cproject"
        if git -C "$project" diff --quiet HEAD -- .cproject; then
            SB_MCUXPRESSO_CLEAN+=("$file")
        else
            warn "$(mcuxpresso_rewrite_name "$file") has changes of your own; the setup does not reset it"
            case $file in
                "$lib"/*) SB_MCUXPRESSO_OWN+=("lib:${file#"$lib/"}") ;;
                *) SB_MCUXPRESSO_OWN+=("apps:${file#"$SB_APPS_DIR/"}") ;;
            esac
        fi
    done
}

# After a headless run: resets the files of SB_MCUXPRESSO_CLEAN that the IDE changed with git checkout; <what> names
# the run in the messages (import, build)
mcuxpresso_reset_rewrites() {
    local what=$1 file
    for file in "${SB_MCUXPRESSO_CLEAN[@]}"; do
        if ! git -C "${file%/*}" diff --quiet HEAD -- .cproject; then
            run_logged git -C "${file%/*}" checkout -- .cproject || die 2 "git checkout -- $file failed"
            say "reset the $what change of $(mcuxpresso_rewrite_name "$file")"
        fi
    done
}

# Step 5 (MCUXpresso): workspace/mcuxpresso-ws/ with the projects of the clones, imported headless without a copy;
# a project that is in the workspace already is not imported again. Afterwards the .cproject files that the IDE
# rewrote are reset with git checkout, but only those that had no changes before. workspace/mcuxpresso.sh starts the
# IDE with this workspace (SWT_GTK3=0 and UBUNTU_MENUPROXY=0 as NXP advises for GNOME).
write_mcuxpresso_workspace() {
    local ws="$SB_ROOT/workspace/mcuxpresso-ws" project name status=0
    local -a imports=() names=()
    if [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: workspace/mcuxpresso-ws/: import sblib, vendor/CMSIS_CORE_LPC11xx, logging and out8-bcu1" \
            "headless without a copy, reset the changes of the IDE to their .cproject files with git checkout;" \
            "write workspace/mcuxpresso.sh"
        return
    fi
    mkdir -p -- "$ws"
    write_starter mcuxpresso.sh "the MCUXpresso IDE" env SWT_GTK3=0 UBUNTU_MENUPROXY=0 \
        "${SB_STATE_VALUES[tool.mcuxpresso]}/ide/mcuxpressoide" -data "$ws"
    say "wrote $SB_ROOT/workspace/mcuxpresso.sh"
    mcuxpresso_projects
    for project in "${SB_MCUXPRESSO_PROJECTS[@]}"; do
        if [[ ! -f $project/.project ]]; then
            die 2 "$project has no .project, the MCUXpresso workspace needs it"
        fi
        name=$(eclipse_project_name "$project")
        if [[ -d $ws/.metadata/.plugins/org.eclipse.core.resources/.projects/$name ]]; then
            say "project $name is in the workspace already"
        else
            imports+=(-import "$project")
            names+=("$name")
        fi
    done
    if ((${#imports[@]} == 0)); then
        return
    fi
    mcuxpresso_note_clean
    say "importing ${names[*]} into $ws (without a copy)"
    mcuxpresso_headless "$SB_MCUXPRESSO_IMPORT_TIMEOUT" "${imports[@]}" || status=$?
    mcuxpresso_reset_rewrites import
    if ((status != 0)); then
        die 2 "the import into $ws $(headless_end "$status" "$SB_MCUXPRESSO_IMPORT_TIMEOUT"), see setup.log"
    fi
}

# <text> as a JSON string
json_string() {
    local text=$1
    text=${text//\\/\\\\}
    text=${text//\"/\\\"}
    text=${text//$'\t'/\\t}
    text=${text//$'\n'/\\n}
    printf '"%s"' "$text"
}

# A task of tasks.json: <label> <command> [<argument> ...], run without a shell
json_task() {
    local label=$1 command=$2 arg sep=""
    shift 2
    printf '        {\n            "label": %s,\n            "type": "process",\n' "$(json_string "$label")"
    printf '            "command": %s,\n            "args": [' "$(json_string "$command")"
    for arg in "$@"; do
        printf '%s%s' "$sep" "$(json_string "$arg")"
        sep=", "
    done
    printf '],\n            "problemMatcher": []\n        }'
}

# workspace/<name>: starts <program> [<argument> ...] with the tools of selfbus-env.sh (written in step 7)
write_starter() {
    local file="$SB_ROOT/workspace/$1" text="$2 of the Selfbus setup"
    shift 2
    {
        printf '#!/usr/bin/env bash\n# Starts %s with the tools of selfbus-env.sh, written by selfbus-setup.sh\n' \
            "$text"
        printf 'set -euo pipefail\nif [[ ! -f %q ]]; then\n' "$SB_ENV_FILE"
        printf '    printf "%%s is missing, run selfbus-setup.sh to the end first\\n" %q >&2\n' "$SB_ENV_FILE"
        printf '    exit 1\nfi\n'
        printf 'source %q\nexec' "$SB_ENV_FILE"
        printf ' %q' "$@"
        printf ' "$@"\n'
    } > "$file"
    chmod +x -- "$file"
}

# The projects of the build check in SB_WORKSPACE_PROJECTS; each is a folder of the VS Code workspace of its own,
# because CMake Tools takes only the root of a folder and the roots of the repositories have no CMakePresets.json
workspace_projects() {
    SB_WORKSPACE_PROJECTS=("$SB_APPS_DIR/actuators/outputs/out8-bcu1")
    if [[ ${SB_OPT[no_rp]} == 0 ]]; then
        SB_WORKSPACE_PROJECTS+=("$(lib_dir)/examples/rp2350-smoke" "$(lib_dir)/examples/rp2350-knx-bcu1")
    fi
}

# compile_commands.json of <project> from step 7: the presets write it to their binaryDir cmake-build/<preset>/;
# out8-bcu1 is built with the configure presets arm (7b) and rp2350-pico2 (7d), the examples with rp2350-pico2
compile_commands_of() {
    local preset=rp2350-pico2
    if [[ ${1##*/} == out8-bcu1 && ${SB_OPT[no_rp]} == 1 ]]; then
        preset=arm
    fi
    printf '%s/cmake-build/%s/compile_commands.json\n' "$1" "$preset"
}

# Step 5: workspace/ in the setup folder, not in the repositories, with the starter code.sh or clion.sh that loads
# selfbus-env.sh and starts the IDE. For VS Code also selfbus.code-workspace with the projects of the build check, the
# library and the apps (code completion from the compile_commands.json of step 7), and workspace/.vscode/ with the
# flash tasks and the debug configuration of Cortex-Debug. picotool flashes over USB in BOOTSEL mode, OpenOCD over the
# probe; the ELF is the launch target of CMake Tools. JSON without comments.
write_workspace() {
    local ide=$1 ws="$SB_ROOT/workspace" lib gdb openocd picotool cfg tasks=() commands=() folders="" item sep=""
    # shellcheck disable=SC2016
    local elf='${command:cmake.launchTargetPath}'
    if [[ $SB_DRY_RUN == 1 ]]; then
        if [[ $ide == vscode ]]; then
            say "plan: write $ws/code.sh, selfbus.code-workspace, .vscode/tasks.json and .vscode/launch.json"
        else
            say "plan: write $ws/clion.sh"
        fi
        return
    fi
    mkdir -p -- "$ws"
    if [[ $ide == clion ]]; then
        write_starter clion.sh CLion "${SB_STATE_VALUES[tool.clion]}/bin/clion.sh"
        say "wrote $ws/clion.sh"
        return
    fi
    write_starter code.sh "VS Code" "${SB_STATE_VALUES[tool.vscode]}/bin/code" "$ws/selfbus.code-workspace"
    workspace_projects
    lib=$(lib_dir)
    gdb=$(gdb_path)
    openocd="$SB_TOOLS_DIR/openocd-${SB_PIN[OPENOCD_VERSION]:-unknown}"
    picotool="$SB_TOOLS_DIR/picotool-${SB_PIN[PICOTOOL_VERSION]:-unknown}/bin/picotool"
    cfg="$lib/openocd/sbdap_pico2.cfg"
    for item in "${SB_WORKSPACE_PROJECTS[@]}"; do
        if [[ -f $item/CMakePresets.json ]]; then
            folders+="        {\"name\": $(json_string "${item##*/}"), \"path\": $(json_string "$item")},"$'\n'
            commands+=("$(json_string "$(compile_commands_of "$item")")")
        else
            warn "$item has no CMakePresets.json, it is not a folder of the workspace"
        fi
    done
    printf -v item '%s, ' "${commands[@]}"
    {
        printf '{\n    "folders": [\n%s' "$folders"
        printf '        {"name": "software-arm-lib", "path": %s},\n' "$(json_string "$lib")"
        printf '        {"name": "software-arm-incubation", "path": %s},\n' "$(json_string "$SB_APPS_DIR")"
        printf '        {"name": "selfbus-setup", "path": "."}\n    ],\n    "settings": {\n'
        # "auto" takes the presets in each folder that has a CMakePresets.json; the other folders have no
        # CMakeLists.txt either, CMake Tools leaves them alone. CMake Tools keeps the chosen configure preset only in
        # the state of VS Code, no setting selects one; configuring on open would ask for a preset in each project at
        # the same time. So it configures only when asked, and C/C++ takes the compile_commands.json of the presets
        # built in step 7 (a list is allowed in the workspace). The library is a folder of its own next to the apps.
        printf '        "cmake.useCMakePresets": "auto",\n        "cmake.ignoreCMakeListsMissing": true,\n'
        printf '        "cmake.configureOnOpen": false,\n        "cmake.exportCompileCommandsFile": true,\n'
        printf '        "cmake.cmakePath": %s,\n' "$(json_string "${SB_STATE_VALUES[tool.cmake]:-cmake}")"
        printf '        "C_Cpp.default.compileCommands": [%s]\n    }\n}\n' "${item%, }"
    } > "$ws/selfbus.code-workspace"
    if [[ ${SB_OPT[no_rp]} == 0 ]]; then
        # picotool without USB (step 4c) cannot load over BOOTSEL
        if [[ ${SB_STATE_VALUES[picotool.usb]:-} != no ]]; then
            tasks+=("$(json_task "RP2350: flash over USB (BOOTSEL, picotool load -x)" "$picotool" load -x "$elf")")
        fi
        if [[ ${SB_OPT[no_debug]} == 0 ]]; then
            # Braces keep an ELF path with spaces together for the Tcl of OpenOCD
            tasks+=("$(json_task "RP2350: flash over the probe (OpenOCD program)" "$openocd/bin/openocd" \
                       -s "$openocd/openocd/scripts" -f "$cfg" -c "program {$elf} verify reset exit")")
        fi
    fi
    mkdir -p -- "$ws/.vscode"
    {
        printf '{\n    "version": "2.0.0",\n    "tasks": ['
        for item in "${tasks[@]}"; do
            printf '%s\n%s' "$sep" "$item"
            sep=","
        done
        if ((${#tasks[@]} > 0)); then
            printf '\n    '
        fi
        printf ']\n}\n'
    } > "$ws/.vscode/tasks.json"
    {
        printf '{\n    "version": "0.2.0",\n    "configurations": ['
        if [[ ${SB_OPT[no_rp]} == 0 && ${SB_OPT[no_debug]} == 0 ]]; then
            printf '\n        {\n            "name": "RP2350: debug over the probe (Cortex-Debug, OpenOCD)",\n'
            printf '            "type": "cortex-debug",\n            "request": "launch",\n'
            printf '            "servertype": "openocd",\n            "cwd": %s,\n' "$(json_string "$lib")"
            printf '            "executable": %s,\n' "$(json_string "$elf")"
            printf '            "serverpath": %s,\n' "$(json_string "$openocd/bin/openocd")"
            printf '            "searchDir": [%s],\n' "$(json_string "$openocd/openocd/scripts")"
            printf '            "configFiles": [%s],\n' "$(json_string "$cfg")"
            printf '            "gdbPath": %s,\n' "$(json_string "$gdb")"
            printf '            "armToolchainPath": %s,\n' "$(json_string "${gdb%/*}")"
            printf '            "runToEntryPoint": "main"\n        }\n    '
        fi
        printf ']\n}\n'
    } > "$ws/.vscode/launch.json"
    say "wrote $ws/code.sh, selfbus.code-workspace, .vscode/tasks.json and .vscode/launch.json"
}

# Step 5: IDE, from --ide or asked; Enter and --yes take vscode
step_5() {
    local pins
    if [[ -z ${SB_OPT[ide]} ]]; then
        ask "IDE (${SB_IDES[*]})" "$SB_DEFAULT_IDE"
        check_ide_choice "$SB_ANSWER"
        SB_OPT[ide]=$SB_ANSWER
        # Step 0 counted the default; an IDE that needs more is checked again before its download
        if ((SB_MIN_FREE_GB[${SB_OPT[ide]}] > SB_MIN_FREE_GB[$SB_DEFAULT_IDE])); then
            check_free_space "${SB_OPT[ide]}"
        fi
        if [[ ${SB_OPT[ide]} == mcuxpresso ]]; then
            check_mcuxpresso_distro
            check_mcuxpresso_space
        fi
    fi
    # A run that stops in this step (MCUXpresso waits for its download) continues with this IDE
    save_state
    if [[ ${SB_OPT[ide]} == none ]]; then
        say "IDE: none (--ide none); use selfbus-env.sh with CMake and an editor of your choice"
        return
    fi
    pins="$(lib_dir)/script/tool-pins.txt"
    if [[ ! -f $pins ]]; then
        if [[ $SB_DRY_RUN == 1 && ${SB_OPT[ide]} == mcuxpresso ]]; then
            say "plan: MCUXpresso IDE: file name, size and SHA-256 come from script/tool-pins.txt of the library," \
                "which is cloned in step 3 (not yet); then wait for the download in downloads/, check it, install it" \
                "with sudo after a question and import the projects into workspace/mcuxpresso-ws/"
            return
        elif [[ $SB_DRY_RUN == 1 ]]; then
            say "plan: set up ${SB_OPT[ide]} as pinned in script/tool-pins.txt of the library"
            return
        fi
        die 2 "the library has no script/tool-pins.txt with the pins of ${SB_OPT[ide]} (--ide none skips the IDE)"
    fi
    read_pins "$pins"
    case ${SB_OPT[ide]} in
        vscode) setup_vscode "$pins" ;;
        clion) setup_clion "$pins" ;;
        mcuxpresso)
            setup_mcuxpresso "$pins"
            write_mcuxpresso_workspace
            return
            ;;
    esac
    write_workspace "${SB_OPT[ide]}"
}

# Step 6a: the pinned xPack OpenOCD in tools/openocd-<version>/
setup_openocd() {
    local pins=$1 target file url
    check_download_pins "$pins" OPENOCD
    target="$SB_TOOLS_DIR/openocd-${SB_PIN[OPENOCD_VERSION]}"
    file=${SB_PIN[OPENOCD_LINUX_X86_64_FILE]}
    url="${SB_SETUP_FAKE_OPENOCD_BASE_URL:-${SB_PIN[OPENOCD_BASE_URL]}}/$file"
    if [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: download $url (SHA-256 ${SB_PIN[OPENOCD_LINUX_X86_64_SHA256]}) and extract it to $target"
        return
    elif [[ -x $target/bin/openocd ]]; then
        say "OpenOCD ${SB_PIN[OPENOCD_VERSION]} already in $target"
    else
        download_checked "$url" "$file" "${SB_PIN[OPENOCD_LINUX_X86_64_SHA256]}" \
                         "${SB_SETUP_FAKE_OPENOCD_BASE_URL:+file}"
        extract_tool "$file" bin/openocd "$target"
        say "OpenOCD ${SB_PIN[OPENOCD_VERSION]} extracted to $target"
    fi
    SB_STATE_VALUES[tool.openocd]=$target
    SB_STATE_VALUES[hash.openocd]=${SB_PIN[OPENOCD_LINUX_X86_64_SHA256]}
}

# One line of the udev rule for <vendor:product>
udev_rule() {
    local text=$1 id=$2
    printf '# %s\nATTRS{idVendor}=="%s", ATTRS{idProduct}=="%s", MODE="660", GROUP="plugdev", TAG+="uaccess"\n' \
        "$text" "${id%%:*}" "${id##*:}"
}

# Groups of <user> (id -nG)
user_groups() {
    if [[ -n ${SB_SETUP_FAKE_GROUPS+set} ]]; then
        printf '%s\n' "$SB_SETUP_FAKE_GROUPS"
    else
        id -nG "$1"
    fi
}

# Step 6b: the udev rule for the probes in the folder. It goes to /etc/udev/rules.d/ and the user to the groups
# plugdev and dialout (UART of the probe) only after a yes (--yes needs --allow-sudo); otherwise the commands are shown.
setup_udev() {
    local rules="$SB_ROOT/$SB_UDEV_RULES_NAME"
    local installed="${SB_SETUP_FAKE_UDEV_RULES_DIR:-/etc/udev/rules.d}/$SB_UDEV_RULES_NAME"
    local user group groups="" line
    local -a commands
    if [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: write $rules, offer to copy it to /etc/udev/rules.d/ and to add the user to plugdev and dialout"
        return
    fi
    {
        printf '# udev rule for the debug probes of the Selfbus setup, written by selfbus-setup.sh\n'
        udev_rule "Raspberry Pi Debug Probe (CMSIS-DAP)" "$SB_USB_ID_DEBUG_PROBE"
        udev_rule "RP2350 in BOOTSEL mode (picotool)" "$SB_USB_ID_RP2350_BOOT"
        udev_rule "SBDAP (CMSIS-DAP)" "$SB_USB_ID_SBDAP"
    } > "$rules"
    say "wrote $rules"
    user=$(id -un)
    for group in plugdev dialout; do
        if [[ " $(user_groups "$user") " != *" $group "* ]]; then
            groups+="${groups:+,}$group"
        fi
    done
    commands=("sudo install -m 0644 $(printf '%q' "$rules") $installed" "sudo udevadm control --reload-rules")
    if [[ -n $groups ]]; then
        commands+=("sudo usermod -aG $groups $user")
    fi
    if [[ -f $installed && -z $groups ]] && cmp -s -- "$rules" "$installed"; then
        say "udev rule already installed, $user is in plugdev and dialout"
        SB_STATE_VALUES[udev]="installed"
        return
    fi
    if command -v sudo > /dev/null 2>&1 && command -v udevadm > /dev/null 2>&1; then
        if { [[ $SB_YES == 1 && $SB_ALLOW_SUDO == 1 ]]; } ||
           { [[ $SB_YES == 0 ]] && confirm "Install the udev rule and add $user to plugdev and dialout with sudo?" y; }
        then
            if run_logged sudo install -m 0644 -- "$rules" "$installed" &&
               run_logged sudo udevadm control --reload-rules &&
               { [[ -z $groups ]] || run_logged sudo usermod -aG "$groups" "$user"; }; then
                SB_STATE_VALUES[udev]="installed"
                SB_GROUPS_ADDED=$groups
                say "udev rule installed; plug the probe in again (and log in again if groups were added)"
                return
            fi
            warn "installing the udev rule failed, see setup.log"
        fi
    fi
    printf -v line '%s; ' "${commands[@]}"
    SB_STATE_VALUES[udev]="not installed, to install: ${line%; }"
    say "udev rule not installed; to install it later:"
    for line in "${commands[@]}"; do
        say "  $line"
    done
}

# Step 6c and 7: <gdb> --version. If GDB does not start, the missing libraries (ldd) and a package proposal are shown;
# never fatal.
check_gdb() {
    local gdb=$1 out lib packages=()
    if [[ ! -x $gdb ]]; then
        SB_STATE_VALUES[gdb]="not found ($gdb)"
        warn "GDB not found: $gdb"
        return 1
    fi
    if out=$("$gdb" --version 2>&1); then
        SB_STATE_VALUES[gdb]=${out%%$'\n'*}
        say "GDB: ${SB_STATE_VALUES[gdb]}"
        return 0
    fi
    warn "$gdb --version failed: ${out%%$'\n'*}"
    while read -r lib _; do
        say "  ldd: $lib => not found"
        case $lib in
            libncurses.so.5 | libtinfo.so.5) packages+=(libncurses5 libtinfo5) ;;
            libncursesw.so.6 | libtinfo.so.6) packages+=(libncursesw6 libtinfo6) ;;
            libpython3*) packages+=("${lib%%.so*}") ;;
            *) packages+=("<apt-file search $lib>") ;;
        esac
    done < <(ldd "$gdb" 2>/dev/null | grep 'not found' || true)
    SB_STATE_VALUES[gdb]="does not start (${out%%$'\n'*}), packages: ${packages[*]:-unknown}"
    say "GDB needs: sudo apt-get install -y ${packages[*]:-<see ldd above>}"
    return 1
}

# Path of arm-none-eabi-gdb in the Arm GNU Toolchain that build-lpc.cmake downloads
gdb_path() {
    printf '%s/.toolchain/arm-gnu-toolchain-%s/bin/arm-none-eabi-gdb\n' "$(lib_dir)" \
        "${SB_PIN[ARM_GNU_VERSION]:-unknown}"
}

# Step 6: debug tools for CMSIS-DAP probes (RP2350 and LPC11xx): OpenOCD, udev rule, GDB
step_6() {
    local pins gdb
    if [[ ${SB_OPT[no_debug]} == 1 ]]; then
        say "debug tools: skipped (--no-debug)"
        return
    fi
    pins="$(lib_dir)/script/tool-pins.txt"
    if [[ -f $pins ]]; then
        read_pins "$pins"
        setup_openocd "$pins"
    elif [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: download the OpenOCD pinned in script/tool-pins.txt of the library to tools/"
    else
        die 2 "the library has no script/tool-pins.txt with the OpenOCD pins (--no-debug skips them)"
    fi
    setup_udev
    gdb=$(gdb_path)
    if [[ -x $gdb ]]; then
        check_gdb "$gdb" || true
    else
        say "GDB comes with the Arm GNU Toolchain of the build check, step 7 checks it"
    fi
}

# Step 7 (a): build-lpc.cmake in the library. A foreign arm-none-eabi-gcc or ninja is not taken: either the copies in
# .toolchain/ are passed, or find_program is switched off for PATH, the system paths and the CMake environment
# variables (CMAKE_PROGRAM_PATH, CMAKE_PREFIX_PATH), so that the pinned ones are downloaded.
check_build_lpc() {
    local lib=$1 cmake=$2 arm=$3 ninja=$4 args=()
    if [[ ! -f $lib/script/build-lpc.cmake ]]; then
        say "(a) FAIL: no script/build-lpc.cmake in the library of the profile ${SB_OPT[profile]}"
        return 1
    fi
    if [[ -x $arm/bin/arm-none-eabi-gcc ]]; then
        args+=("-DARM_TOOLCHAIN_PATH=$arm")
    fi
    if [[ -x $ninja/ninja ]]; then
        args+=("-DNINJA=$ninja/ninja")
    fi
    if ((${#args[@]} < 2)); then
        args+=(-DCMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH=OFF -DCMAKE_FIND_USE_CMAKE_SYSTEM_PATH=OFF
               -DCMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH=OFF)
    fi
    if [[ ${SB_OPT[no_download]} == 1 ]]; then
        args+=(-DSB_NO_DOWNLOAD=ON)
    fi
    say "(a) cmake ${args[*]} -P script/build-lpc.cmake"
    if ! run_in "$lib" env -u ARM_TOOLCHAIN_PATH SOURCE_DATE_EPOCH="$SB_SOURCE_DATE_EPOCH" "$cmake" "${args[@]}" \
         -P script/build-lpc.cmake; then
        say "(a) FAIL: build-lpc.cmake failed, see setup.log"
        return 1
    fi
    say "(a) PASS"
}

# Step 7 (b): out8-bcu1 of the apps with the toolchain and Ninja from .toolchain/
check_out8() {
    local cmake=$1 arm=$2 ninja=$3 dir="$SB_APPS_DIR/actuators/outputs/out8-bcu1" config failed=0
    local -a bins=() configs=() outputs=()
    if [[ ! -f $dir/CMakePresets.json ]]; then
        say "(b) FAIL: $dir/CMakePresets.json missing"
        return 1
    fi
    if [[ ! -x $arm/bin/arm-none-eabi-gcc || ! -x $ninja/ninja ]]; then
        say "(b) FAIL: no Arm GNU Toolchain or Ninja in .toolchain/ (from (a))"
        return 1
    fi
    say "(b) out8-bcu1: cmake --workflow --preset build-arm-all --fresh"
    if ! run_in "$dir" env ARM_TOOLCHAIN_PATH="$arm" PATH="$ninja:$(dirname -- "$cmake"):$PATH" \
         SOURCE_DATE_EPOCH="$SB_SOURCE_DATE_EPOCH" "$cmake" --workflow --preset build-arm-all --fresh; then
        say "(b) FAIL: out8-bcu1 build failed, see setup.log"
        return 1
    fi
    # Each built configuration needs an image, also when the workflow ends with 0 (a project without an objcopy step
    # links only). Ninja Multi-Config creates the folder <config>/ of each configuration in CMAKE_CONFIGURATION_TYPES
    # when it configures, the workflow builds only some of them: a configuration counts as built when its folder has a
    # link output (*.elf, *.axf) or an image (*.bin); the number of variants is up to the project.
    shopt -s nullglob
    for config in "$dir/cmake-build/arm"/build-*.ninja; do
        config=${config##*/build-}
        config=${config%.ninja}
        bins=("$dir/cmake-build/arm/$config"/*.bin)
        outputs=("$dir/cmake-build/arm/$config"/*.elf "$dir/cmake-build/arm/$config"/*.axf "${bins[@]}")
        if ((${#outputs[@]} == 0)); then
            continue
        fi
        configs+=("$config")
        if ((${#bins[@]} == 0)); then
            say "(b) FAIL: no $config image in cmake-build/arm/$config, see setup.log"
            failed=1
        else
            say "(b) ${#bins[@]} $config images"
        fi
    done
    shopt -u nullglob
    if ((${#configs[@]} == 0)); then
        say "(b) FAIL: no configuration built in cmake-build/arm, see setup.log"
        failed=1
    fi
    if [[ $failed == 1 ]]; then
        return 1
    fi
    say "(b) PASS"
}

# Step 7 (c): host tests of the library as in the CI
check_host_tests() {
    local lib=$1 cmake=$2 ninja=$3 dir="$1/test/lib-test-cases" bin
    bin="$(dirname -- "$cmake")"
    say "(c) host tests in test/lib-test-cases (x64, debug-x64, test-debug-x64)"
    if run_in "$dir" env PATH="$ninja:$bin:$PATH" "$cmake" --preset x64 &&
       run_in "$dir" env PATH="$ninja:$bin:$PATH" "$cmake" --build --preset debug-x64 &&
       run_in "$dir" env PATH="$ninja:$bin:$PATH" "$bin/ctest" --preset test-debug-x64 --output-on-failure \
              --no-tests=error; then
        say "(c) PASS"
        return 0
    fi
    say "(c) FAIL: host tests failed, see setup.log"
    return 1
}

# Step 7 (d): RP2350 builds as in the CI, two examples of the library and out8-bcu1 of the apps
check_rp_builds() {
    local lib=$1 cmake=$2 arm=$3 ninja=$4 dir failed=0
    local -a dirs=("$lib/examples/rp2350-smoke" "$lib/examples/rp2350-knx-bcu1"
                   "$SB_APPS_DIR/actuators/outputs/out8-bcu1")
    if [[ ! -x $arm/bin/arm-none-eabi-gcc || ! -x $ninja/ninja ]]; then
        say "(d) FAIL: no Arm GNU Toolchain or Ninja in .toolchain/ (from (a))"
        return 1
    fi
    for dir in "${dirs[@]}"; do
        if [[ ! -f $dir/CMakePresets.json ]]; then
            say "(d) FAIL: $dir/CMakePresets.json missing"
            failed=1
            continue
        fi
        say "(d) ${dir#"$SB_ROOT/"}: cmake --workflow --preset build-rp2350-pico2-all --fresh"
        if ! run_in "$dir" env ARM_TOOLCHAIN_PATH="$arm" PICO_SDK_PATH="${SB_STATE_VALUES[tool.pico_sdk]:-}" \
             PICOTOOL_DIR="${SB_STATE_VALUES[tool.picotool_dir]:-}" PATH="$ninja:$(dirname -- "$cmake"):$PATH" \
             SOURCE_DATE_EPOCH="$SB_SOURCE_DATE_EPOCH" "$cmake" --workflow --preset build-rp2350-pico2-all --fresh; then
            say "(d) FAIL: RP2350 build in $dir failed, see setup.log"
            failed=1
        fi
    done
    if [[ $failed == 0 ]]; then
        say "(d) PASS"
    fi
    return "$failed"
}

# Step 7 (e): host tests of the RP2350 port as in the CI
check_rp_host_tests() {
    local dir="$1/test/rp2350-host" cmake=$2 ninja=$3
    say "(e) RP2350 host tests in test/rp2350-host (workflow host-test)"
    if run_in "$dir" env PICO_SDK_PATH="${SB_STATE_VALUES[tool.pico_sdk]:-}" \
              PATH="$ninja:$(dirname -- "$cmake"):$PATH" "$cmake" --workflow --preset host-test --fresh; then
        say "(e) PASS"
        return 0
    fi
    say "(e) FAIL: RP2350 host tests failed, see setup.log"
    return 1
}

# Step 7 (f): openocd --version and the target configurations for the RP2350 and the LPC11xx
check_openocd() {
    local openocd=$1 cfg failed=0
    if [[ ! -x $openocd/bin/openocd ]]; then
        say "(f) FAIL: no OpenOCD in $openocd"
        return 1
    fi
    SB_STATE_VALUES[openocd.version]=$("$openocd/bin/openocd" --version 2>&1 | head -n 1) || true
    say "(f) ${SB_STATE_VALUES[openocd.version]}"
    for cfg in target/rp2350.cfg target/lpc11xx.cfg; do
        if [[ -f $openocd/openocd/scripts/$cfg ]]; then
            say "(f) $cfg found"
        else
            say "(f) FAIL: $openocd/openocd/scripts/$cfg missing"
            failed=1
        fi
    done
    if [[ $failed == 0 ]]; then
        say "(f) PASS"
    fi
    return "$failed"
}

# Step 7 (h), only with --probe-check: OpenOCD with the configuration of <target> in openocd/ of the library
# (SB_PROBE_CFG) connects to the probe and the target and only reads: init, targets, shutdown (no flash, no reset)
check_probe() {
    local openocd=$1 lib=$2 target=$3
    local cfg="openocd/${SB_PROBE_CFG[$target]}"
    if [[ ! -x $openocd/bin/openocd || ! -f $lib/$cfg ]]; then
        say "(h) FAIL ($target): no OpenOCD in $openocd or no $cfg in the library"
        return 1
    fi
    say "(h) probe check of the $target: openocd -f $cfg -c init -c targets -c shutdown"
    if ! run_in "$lib" "$openocd/bin/openocd" -s "$openocd/openocd/scripts" -f "$cfg" \
         -c init -c targets -c shutdown; then
        say "(h) FAIL ($target): OpenOCD found no probe or no target, see setup.log"
        return 1
    fi
    say "(h) PASS ($target)"
}

# Step 7 (i): the IDE without hardware. It starts with --version; VS Code has the pinned version, commit and extensions
# (code --list-extensions --show-versions); the files in workspace/ are there, the JSON files are valid (python3,
# without it only a warning). Debugging on the board stays manual.
check_ide() {
    local ide=$1 ws="$SB_ROOT/workspace" dir out version commit list name id error failed=0 file
    local -a names files=() json=()
    case $ide in
        vscode)
            dir=${SB_STATE_VALUES[tool.vscode]:-}
            files=("$ws/code.sh")
            json=("$ws/selfbus.code-workspace" "$ws/.vscode/tasks.json" "$ws/.vscode/launch.json")
            if [[ ! -x $dir/bin/code ]] || ! out=$("$dir/bin/code" --version 2>&1); then
                say "(i) FAIL: VS Code in ${dir:-?} does not start with --version, see setup.log"
                log_line "${out:-}"
                return 1
            fi
            version=${out%%$'\n'*}
            out=${out#*$'\n'}
            commit=${out%%$'\n'*}
            SB_STATE_VALUES[ide.version]="$version, commit $commit"
            if [[ $version != "${SB_PIN[VSCODE_VERSION]:-}" || $commit != "${SB_PIN[VSCODE_COMMIT]:-}" ]]; then
                say "(i) FAIL: VS Code ${SB_STATE_VALUES[ide.version]}, pinned are ${SB_PIN[VSCODE_VERSION]:-?} and" \
                    "${SB_PIN[VSCODE_COMMIT]:-?}"
                failed=1
            else
                say "(i) VS Code ${SB_STATE_VALUES[ide.version]}"
            fi
            list=$("$dir/bin/code" --list-extensions --show-versions 2>&1) || list=""
            read -r -a names <<< "${SB_PIN[VSCODE_EXTENSIONS]:-}"
            SB_STATE_VALUES[ide.extensions]=""
            for name in "${names[@]}"; do
                id="${SB_PIN[VSCODE_EXT_${name}_ID]:-?}@${SB_PIN[VSCODE_EXT_${name}_VERSION]:-?}"
                if grep -qixF -- "$id" <<< "$list"; then
                    SB_STATE_VALUES[ide.extensions]+="${SB_STATE_VALUES[ide.extensions]:+, }$id"
                else
                    say "(i) FAIL: extension $id is not installed"
                    failed=1
                fi
            done
            say "(i) extensions: ${SB_STATE_VALUES[ide.extensions]:-none}"
            ;;
        clion)
            dir=${SB_STATE_VALUES[tool.clion]:-}
            files=("$ws/clion.sh")
            if [[ ! -x $dir/bin/clion.sh ]] || ! out=$("$dir/bin/clion.sh" --version 2>&1); then
                say "(i) FAIL: CLion in ${dir:-?} does not start with --version, see setup.log"
                log_line "${out:-}"
                return 1
            fi
            SB_STATE_VALUES[ide.version]=${out%%$'\n'*}
            say "(i) ${SB_STATE_VALUES[ide.version]}"
            ;;
        mcuxpresso)
            # The IDE has no --version; it is not started, 7j builds with it headless
            dir=${SB_STATE_VALUES[tool.mcuxpresso]:-}
            files=("$ws/mcuxpresso.sh")
            if [[ ! -x $dir/ide/mcuxpressoide ]]; then
                say "(i) FAIL: no MCUXpresso IDE in ${dir:-?}/ide/mcuxpressoide"
                return 1
            fi
            SB_STATE_VALUES[ide.version]="MCUXpresso IDE ${dir##*/mcuxpressoide-}"
            say "(i) ${SB_STATE_VALUES[ide.version]} in $dir"
            ;;
    esac
    for file in "${files[@]}" "${json[@]}"; do
        if [[ ! -f $file ]]; then
            say "(i) FAIL: $file missing"
            failed=1
        fi
    done
    if ((${#json[@]} > 0 && failed == 0)); then
        if ! command -v python3 > /dev/null 2>&1; then
            warn "(i) no python3, the JSON files in $ws are not checked"
        elif ! error=$(python3 -c 'import json, sys
for name in sys.argv[1:]:
    with open(name, encoding="utf-8") as f:
        try:
            json.load(f)
        except ValueError as e:
            sys.exit(name + ": " + str(e))' "${json[@]}" 2>&1); then
            say "(i) FAIL: not valid JSON: $error"
            failed=1
        else
            say "(i) workspace files are valid JSON"
        fi
    fi
    # The code completion of VS Code takes the compile_commands.json of the build check (C_Cpp.default.compileCommands)
    if [[ $ide == vscode ]]; then
        workspace_projects
        for name in "${SB_WORKSPACE_PROJECTS[@]}"; do
            file=$(compile_commands_of "$name")
            if [[ -f $name/CMakePresets.json && ! -f $file ]]; then
                say "(i) FAIL: $file missing, the code completion of VS Code needs it"
                failed=1
            fi
        done
    fi
    if [[ $failed == 0 ]]; then
        say "(i) PASS"
    fi
    return "$failed"
}

# Step 7 (j): the MCUXpresso IDE builds headless in its workspace, each build of SB_MCUXPRESSO_BUILDS with -cleanBuild
# and a time limit; PASS needs the exit code 0, "0 errors" in each result line of the IDE and no "Build Failed" (CDT
# writes it when a build fails, also besides a count of errors). The .cproject files that the IDE rewrote are reset
# (only those without changes before); then git status of the library and of the apps must be empty, otherwise the
# changed files are listed; a .cproject that had changes of the developer before (SB_MCUXPRESSO_OWN) is marked, it
# may hold the rewrite of the IDE as well. The size of the outputs is only shown.
check_mcuxpresso_build() {
    local lib build project config dir file start status result failed=0 changes own path entry
    local -a results outputs
    lib=$(lib_dir)
    mcuxpresso_note_clean
    for build in "${SB_MCUXPRESSO_BUILDS[@]}"; do
        project=${build%%/*}
        config=${build#*/}
        say "(j) MCUXpresso headless -cleanBuild $build"
        start=$(wc -l < "$SB_LOG")
        status=0
        mcuxpresso_headless "$SB_MCUXPRESSO_BUILD_TIMEOUT" -cleanBuild "$build" || status=$?
        mapfile -t results < <(tail -n +"$((start + 1))" -- "$SB_LOG" |
                                   grep -oE 'Build Finished\. [0-9]* errors|Build Failed' || true)
        if ((status != 0 || ${#results[@]} == 0)); then
            say "(j) FAIL: $build $(headless_end "$status" "$SB_MCUXPRESSO_BUILD_TIMEOUT"), ${#results[@]} build" \
                "results, see setup.log"
            failed=1
        fi
        for result in "${results[@]}"; do
            if [[ $result != "Build Finished. 0 errors" ]]; then
                say "(j) FAIL: $build: ${result#Build Finished. }, see setup.log"
                failed=1
            fi
        done
        # Size only as information: the outputs in the folder of the configuration
        for dir in "${SB_MCUXPRESSO_PROJECTS[@]}"; do
            if [[ $(eclipse_project_name "$dir") == "$project" ]]; then
                shopt -s nullglob
                outputs=("$dir/$config"/*.axf "$dir/$config"/*.a "$dir/$config"/*.bin)
                shopt -u nullglob
                for file in "${outputs[@]}"; do
                    say "(j) $build: ${file##*/} $(stat -c %s -- "$file") bytes (information)"
                done
            fi
        done
    done
    mcuxpresso_reset_rewrites build
    changes=$(git -C "$lib" status --porcelain | sed 's/^/lib:  /'
              git -C "$SB_APPS_DIR" status --porcelain | sed 's/^/apps: /')
    if [[ -n $changes ]]; then
        say "(j) FAIL: the repositories have changes after the build (git status --porcelain):"
        while IFS= read -r file; do
            # "lib:  " or "apps: ", the status XY and a space, then the path (in quotes if it has a space)
            path=${file:9}
            path=${path#\"}
            path=${path%\"}
            own=0
            for entry in "${SB_MCUXPRESSO_OWN[@]}"; do
                if [[ $entry == "${file%%:*}:$path" ]]; then
                    own=1
                fi
            done
            if [[ $own == 1 ]]; then
                say "(j)   $file (changed before the build; the IDE may have rewritten it too, check before you commit)"
            else
                say "(j)   $file"
            fi
        done <<< "$changes"
        failed=1
    else
        say "(j) git status of the library and the apps: no changes"
    fi
    if [[ $failed == 0 ]]; then
        say "(j) PASS"
    fi
    return "$failed"
}

# The IDE part of setup-report.txt
report_ide() {
    local ws="$SB_ROOT/workspace" flash
    printf '\nIDE:\n'
    case ${SB_OPT[ide]:-none} in
        none)
            printf '  none (--ide none)\n'
            return
            ;;
        vscode)
            printf '  VS Code:    %s, portable mode, settings and extensions in data/ (%s)\n' \
                "${SB_STATE_VALUES[ide.version]:-?}" "${SB_STATE_VALUES[tool.vscode]:-?}"
            printf '  Extensions: %s\n' "${SB_STATE_VALUES[ide.extensions]:-?}"
            printf '              no other extensions are needed; recommendations are off\n'
            if [[ -n ${SB_STATE_VALUES[ide.settings_missing]:-} ]]; then
                printf '  Settings:   %s existed before the setup and lacks %s;\n' \
                    "${SB_STATE_VALUES[tool.vscode]:-?}/data/user-data/User/settings.json" \
                    "${SB_STATE_VALUES[ide.settings_missing]}"
                printf '              delete it and run the setup again with --restart to get them\n'
            fi
            printf '  Space:      about 1.5 GB in tools/ with the extensions\n'
            printf '  Start:      %s (loads selfbus-env.sh)\n' "$ws/code.sh"
            printf '  Workspace:  %s, tasks and launch configuration in %s\n' "$ws/selfbus.code-workspace" "$ws/.vscode"
            printf '  First start: confirm "Trust" for the folders of the workspace, the extensions start only then;\n'
            printf '              the code completion takes the compile_commands.json of the build check\n'
            printf '  Build:      "CMake: Select Configure Preset" once in each project, then "CMake: Build"\n'
            if [[ ${SB_OPT[no_rp]} == 1 ]]; then
                printf '  RP2350 flash and debug: not set up (--no-rp)\n'
            else
                flash=""
                if [[ ${SB_STATE_VALUES[picotool.usb]:-} != no ]]; then
                    flash='"RP2350: flash over USB (BOOTSEL, picotool load -x)"'
                fi
                if [[ ${SB_OPT[no_debug]} == 0 ]]; then
                    flash+="${flash:+ and }"'"RP2350: flash over the probe (OpenOCD program)"'
                fi
                if [[ -n $flash ]]; then
                    printf '  Flash:      tasks %s, for the launch target of CMake Tools\n' "$flash"
                else
                    printf '  Flash:      no task (picotool without USB, no OpenOCD with --no-debug)\n'
                fi
                # Without OpenOCD the line above says it all, there is no probe to name
                if [[ -n $flash && ${SB_STATE_VALUES[picotool.usb]:-} == no ]]; then
                    printf '              no BOOTSEL task: picotool has no USB, flash over the probe\n'
                fi
                if [[ ${SB_OPT[no_debug]} == 1 ]]; then
                    printf '  Debug:      not set up (--no-debug)\n'
                else
                    printf '  Debug:      %s: manual, needs the board\n' \
                        '"RP2350: debug over the probe (Cortex-Debug, OpenOCD)"'
                fi
            fi
            ;;
        clion)
            printf '  CLion:      %s (%s)\n' "${SB_STATE_VALUES[ide.version]:-?}" "${SB_STATE_VALUES[tool.clion]:-?}"
            printf '  License:    your own JetBrains license (or the trial), CLion asks at the first start\n'
            printf '  First start: confirm "Trust Project" when CLion opens a project\n'
            printf '  Space:      about 5.8 GB in tools/\n'
            printf '  Start:      %s (loads selfbus-env.sh, so CLion finds CMake, Ninja and the toolchains)\n' \
                "$ws/clion.sh"
            printf '  Projects:   open a folder with CMakePresets.json, e.g. %s, and enable its presets\n' \
                "$SB_APPS_DIR/actuators/outputs/out8-bcu1"
            printf '              (Settings, Build, Execution, Deployment, CMake); nothing is written to .idea/\n'
            printf '  Flash, debug: picotool and OpenOCD from selfbus-env.sh; debugging on the board: manual\n'
            ;;
        mcuxpresso)
            printf '  MCUXpresso: %s (%s), installed %s\n' "${SB_STATE_VALUES[ide.version]:-?}" \
                "${SB_STATE_VALUES[tool.mcuxpresso]:-?}" "${SB_STATE_VALUES[mcuxpresso.installed]:-?}"
            printf '  License:    accepted by you in the installer of NXP\n'
            printf '  Start:      %s (loads selfbus-env.sh; SWT_GTK3=0 UBUNTU_MENUPROXY=0)\n' "$ws/mcuxpresso.sh"
            printf '  Workspace:  %s: sblib, CMSIS_CORE_LPC11xx, logger and out8-bcu1 of the clones, not copied;\n' \
                "$ws/mcuxpresso-ws"
            printf '              %s\n' \
                "the IDE rewrites their .cproject files whenever it ends, also when you close its" \
                "window; do not commit that, reset it with git checkout -- '*.cproject' (if you" \
                "changed nothing else in them); the setup resets them after its own runs"
            printf '  Build:      7j builds %s headless\n' "${SB_MCUXPRESSO_BUILDS[*]}"
            if [[ ${SB_STATE_VALUES[mcuxpresso.libpython]:-} == missing ]]; then
                printf '  libpython3.8: missing, the GDB of the IDE toolchain may not start\n'
            fi
            printf '  Debug:      not set up in the IDE (no LinkServer)\n'
            ;;
    esac
    printf '  LPC11xx debugging: not in the workspace yet; probe check with --probe-check --probe-target lpc1115\n'
}

# The part "not in the folder" of setup-report.txt: what sudo installed outside of the setup folder and how to
# remove it. The Debian package of the MCUXpresso IDE comes from dpkg -S of its folder, the packages that NXP's
# installer adds from dpkg-query (step 5); the folders the IDE writes to the home folder are looked for now.
report_not_in_folder() {
    local dir=${SB_STATE_VALUES[tool.mcuxpresso]:-} package=${SB_STATE_VALUES[mcuxpresso.package]:-} name homes=""
    local companions=${SB_STATE_VALUES[mcuxpresso.companions]:-}
    if [[ ${SB_OPT[ide]:-none} != mcuxpresso || -z $dir ]]; then
        return
    fi
    printf '\nNot in the folder:\n'
    printf '  %s: MCUXpresso IDE, installed %s\n' "$dir" "${SB_STATE_VALUES[mcuxpresso.installed]:-?}"
    if [[ -n $package ]]; then
        printf '    Debian package %s, remove it with: sudo dpkg -r %s\n' "$package" "$package"
    else
        printf '    Debian package unknown (dpkg -S %s found none); remove it with: sudo dpkg -r <package>\n' "$dir"
    fi
    printf '    NXP recommends a restart after the installation\n'
    if [[ -n $companions ]]; then
        printf '  Packages of NXP'"'"'s installer: %s\n' "$companions"
        printf '    remove each one you do not need with: sudo dpkg -r <package>\n'
    fi
    printf '  The installer of NXP may also have installed libpython3.8 and dfu-util with apt\n'
    printf '    (sudo apt-get remove <package> if nothing else needs them)\n'
    for name in mcuxpresso .eclipse .p2 .nxp; do
        if [[ -d $HOME/$name ]]; then
            homes+="${homes:+ }$HOME/$name"
        fi
    done
    if [[ -n $homes ]]; then
        printf '  Folders of the IDE in your home folder: %s\n' "$homes"
        printf '    remove them by hand after removing the IDE, .eclipse and .p2 only if no other Eclipse uses them\n'
    fi
}

write_env() {
    local cmake=$1 arm=$2 ninja=$3 dir picotool=${SB_STATE_VALUES[tool.picotool_dir]:-}
    local -a path=("$ninja")
    # Only a downloaded CMake (tools/); a system CMake is in PATH anyway, and /usr/bin in front would hide the pinned
    # tools behind system packages of the same name
    if [[ $(dirname -- "$cmake") == "$SB_ROOT"/* ]]; then
        path+=("$(dirname -- "$cmake")")
    fi
    path+=("$arm/bin")
    # PICOTOOL_DIR is <prefix>/lib/cmake/picotool, the program is in <prefix>/bin
    if [[ -n $picotool && -x ${picotool%/*/*/*}/bin/picotool ]]; then
        path+=("${picotool%/*/*/*}/bin")
    fi
    if [[ -n ${SB_STATE_VALUES[tool.openocd]:-} ]]; then
        path+=("${SB_STATE_VALUES[tool.openocd]}/bin")
    fi
    {
        printf '# Written by selfbus-setup.sh %(%Y-%m-%d %H:%M:%S)T. Use: source selfbus-env.sh\n' -1
        printf '# Profile %s\n' "${SB_OPT[profile]}"
        printf '# lib  %s %s %s\n' "${SB_OPT[lib_url]}" "${SB_OPT[lib_branch]}" "${SB_STATE_VALUES[hash.lib]:-}"
        printf '# apps %s %s %s\n' "${SB_OPT[apps_url]}" "${SB_OPT[apps_branch]}" "${SB_STATE_VALUES[hash.apps]:-}"
        printf 'export ARM_TOOLCHAIN_PATH=%q\n' "$arm"
        # cmake/sblib_repo.cmake of the apps takes the library from here without the warning of its fallback
        printf 'export SB_PATH_TO_SBLIB_REPO=%q\n' "$(lib_dir)"
        if [[ -n ${SB_STATE_VALUES[tool.pico_sdk]:-} ]]; then
            printf 'export PICO_SDK_PATH=%q\n' "${SB_STATE_VALUES[tool.pico_sdk]}"
        fi
        if [[ -n ${SB_STATE_VALUES[tool.picotool_dir]:-} ]]; then
            printf 'export PICOTOOL_DIR=%q\n' "${SB_STATE_VALUES[tool.picotool_dir]}"
        fi
        printf 'export PATH='
        for dir in "${path[@]}"; do
            printf '%q:' "$dir"
        done
        printf '"$PATH"\n'
    } > "$SB_ENV_FILE"
    say "wrote $SB_ENV_FILE"
}

tool_version() {
    if [[ -x $1 ]]; then
        "$1" --version 2>/dev/null | head -n 1
    else
        printf 'not found\n'
    fi
}

write_report() {
    local cmake=$1 arm=$2 ninja=$3 lib=$4 step summary bins=()
    summary="$lib/build-lpc/build-lpc-summary.txt"
    {
        printf 'Selfbus setup report, %(%Y-%m-%d %H:%M:%S)T\n\n' -1
        printf 'Folder:  %s\n' "$SB_ROOT"
        printf 'Profile: %s\n' "${SB_OPT[profile]}"
        printf 'lib:     %s %s %s\n' "${SB_OPT[lib_url]}" "${SB_OPT[lib_branch]}" "${SB_STATE_VALUES[hash.lib]:-}"
        printf 'apps:    %s %s %s\n' "${SB_OPT[apps_url]}" "${SB_OPT[apps_branch]}" "${SB_STATE_VALUES[hash.apps]:-}"
        printf 'Layout:  library %s next to the apps %s\n' "$lib" "$SB_APPS_DIR"
        printf 'SOURCE_DATE_EPOCH: %s\n\n' "$SB_SOURCE_DATE_EPOCH"
        printf 'Steps:\n'
        for step in "${SB_STEPS[@]}" 7a 7b 7c 7d 7e 7f 7g 7h 7i 7j; do
            printf '  %-3s %s\n' "$step" "${SB_RESULT[$step]:-PASS (earlier run)}"
        done
        printf '\nTools:\n'
        printf '  CMake:    %s (%s)\n' "$(tool_version "$cmake")" "$cmake"
        printf '  Arm GNU:  %s (%s)\n' "$(tool_version "$arm/bin/arm-none-eabi-gcc")" "$arm"
        printf '  Ninja:    %s (%s)\n' "$(tool_version "$ninja/ninja")" "$ninja"
        if [[ ${SB_OPT[no_rp]} == 1 ]]; then
            printf '  Pico SDK, picotool: not set up (--no-rp)\n'
        else
            printf '  Pico SDK: %s, commit %s (%s)\n' "${SB_PIN[PICO_SDK_VERSION]:-?}" \
                "${SB_STATE_VALUES[hash.pico_sdk]:-?}" "${SB_STATE_VALUES[tool.pico_sdk]:-?}"
            printf '  picotool: %s, commit %s, USB %s (PICOTOOL_DIR %s)\n' "${SB_PIN[PICOTOOL_VERSION]:-?}" \
                "${SB_STATE_VALUES[hash.picotool]:-?}" "${SB_STATE_VALUES[picotool.usb]:-?}" \
                "${SB_STATE_VALUES[tool.picotool_dir]:-?}"
            # With --no-debug there is no probe to name; the lines on OpenOCD and the IDE say the rest
            if [[ ${SB_STATE_VALUES[picotool.usb]:-} == no && ${SB_OPT[no_debug]} == 0 ]]; then
                printf '            no USB: flash over the debug probe\n'
            fi
        fi
        if [[ ${SB_OPT[no_debug]} == 1 ]]; then
            printf '  OpenOCD, udev, GDB: not set up (--no-debug)\n'
        else
            printf '  OpenOCD:  %s, SHA-256 %s (%s)\n' "${SB_STATE_VALUES[openocd.version]:-?}" \
                "${SB_STATE_VALUES[hash.openocd]:-?}" "${SB_STATE_VALUES[tool.openocd]:-?}"
            printf '  GDB:      %s\n' "${SB_STATE_VALUES[gdb]:-?}"
            printf '  udev:     %s\n' "${SB_STATE_VALUES[udev]:-?}"
        fi
        report_ide
        report_not_in_folder
        printf '\nbuild-lpc-summary.txt:\n'
        if [[ -f $summary ]]; then
            cat -- "$summary"
        else
            printf '  (missing)\n'
        fi
        printf '\nout8-bcu1 images (SHA-256):\n'
        shopt -s nullglob
        bins=("$SB_APPS_DIR"/actuators/outputs/out8-bcu1/cmake-build/arm/*/*.bin)
        shopt -u nullglob
        if ((${#bins[@]} > 0)); then
            (cd -- "$SB_APPS_DIR/actuators/outputs/out8-bcu1/cmake-build/arm" &&
             sha256sum -- "${bins[@]#"$SB_APPS_DIR/actuators/outputs/out8-bcu1/cmake-build/arm/"}")
        else
            printf '  (none)\n'
        fi
        printf '\n'
        if [[ ${SB_RESULT[7]:-} == FAIL ]]; then
            printf 'The build check failed: fix the FAIL items first\n'
        fi
        printf 'Next:\n'
        final_hints | sed 's/^/  /'
    } > "$SB_REPORT"
    say "wrote $SB_REPORT"
}

# The last lines of a run, in setup-report.txt and on the console. The script does not change ~/.bashrc.
final_hints() {
    case ${SB_OPT[ide]:-none} in
        vscode) printf 'Start VS Code: "%s"\n' "$SB_ROOT/workspace/code.sh" ;;
        clion) printf 'Start CLion: "%s"\n' "$SB_ROOT/workspace/clion.sh" ;;
        mcuxpresso)
            if [[ ${SB_STATE_VALUES[mcuxpresso.installed]:-} == "by this setup" ]]; then
                printf 'Restart the computer: NXP recommends it after the installation of the MCUXpresso IDE\n'
            fi
            printf 'Start MCUXpresso: "%s"\n' "$SB_ROOT/workspace/mcuxpresso.sh"
            ;;
    esac
    printf 'Use: source "%s"\n' "$SB_ENV_FILE"
    printf 'For every new shell add this line to ~/.bashrc: source "%s"\n' "$SB_ENV_FILE"
    if [[ -n $SB_GROUPS_ADDED ]]; then
        printf 'Log in again: the groups %s were added in this run\n' "$SB_GROUPS_ADDED"
    fi
}

# Step 7: build check, selfbus-env.sh and report
step_7() {
    local lib cmake arm ninja ok=1
    lib=$(lib_dir)
    if [[ $SB_DRY_RUN == 1 ]]; then
        say "plan: (a) cmake [-D...] -P script/build-lpc.cmake in $lib (SOURCE_DATE_EPOCH=$SB_SOURCE_DATE_EPOCH)"
        say "plan: (b) cmake --workflow --preset build-arm-all in actuators/outputs/out8-bcu1"
        if [[ ${SB_OPT[with_host_tests]} == 1 ]]; then
            say "plan: (c) host tests in test/lib-test-cases"
        fi
        if [[ ${SB_OPT[no_rp]} == 0 ]]; then
            say "plan: (d) cmake --workflow --preset build-rp2350-pico2-all in examples/rp2350-smoke," \
                "examples/rp2350-knx-bcu1 and out8-bcu1"
            if [[ ${SB_OPT[with_host_tests]} == 1 ]]; then
                say "plan: (e) RP2350 host tests in test/rp2350-host"
            fi
        fi
        if [[ ${SB_OPT[no_debug]} == 0 ]]; then
            say "plan: (f) openocd --version, target/rp2350.cfg and target/lpc11xx.cfg; (g) arm-none-eabi-gdb --version"
            if [[ $SB_PROBE_CHECK == 1 ]]; then
                say "plan: (h) probe check of the $SB_PROBE_TARGET," \
                    "openocd -f openocd/${SB_PROBE_CFG[$SB_PROBE_TARGET]} -c init -c targets -c shutdown"
            fi
        fi
        case ${SB_OPT[ide]:-none} in
            vscode) say "plan: (i) vscode --version, the pinned extensions of VS Code and the files in workspace/" ;;
            clion) say "plan: (i) clion --version and the files in workspace/" ;;
            mcuxpresso)
                say "plan: (i) the MCUXpresso IDE in $(mcuxpresso_prefix) and the files in workspace/"
                say "plan: (j) MCUXpresso headless -cleanBuild ${SB_MCUXPRESSO_BUILDS[*]}, 0 errors; then git status" \
                    "of the library and the apps without changes"
                ;;
        esac
        say "plan: write $SB_ENV_FILE and $SB_REPORT"
        return
    fi
    cmake=${SB_STATE_VALUES[tool.cmake]:-cmake}
    if [[ -f $lib/script/tool-pins.txt ]]; then
        read_pins "$lib/script/tool-pins.txt"
    fi
    arm="$lib/.toolchain/arm-gnu-toolchain-${SB_PIN[ARM_GNU_VERSION]:-unknown}"
    ninja="$lib/.toolchain/ninja-${SB_PIN[NINJA_VERSION]:-unknown}"
    if check_build_lpc "$lib" "$cmake" "$arm" "$ninja"; then
        SB_RESULT[7a]=PASS
    else
        SB_RESULT[7a]=FAIL
        ok=0
    fi
    if check_out8 "$cmake" "$arm" "$ninja"; then
        SB_RESULT[7b]=PASS
    else
        SB_RESULT[7b]=FAIL
        ok=0
    fi
    if [[ ${SB_OPT[with_host_tests]} == 0 ]]; then
        SB_RESULT[7c]="SKIP (no --with-host-tests)"
    elif check_host_tests "$lib" "$cmake" "$ninja"; then
        SB_RESULT[7c]=PASS
    else
        SB_RESULT[7c]=FAIL
        ok=0
    fi
    if [[ ${SB_OPT[no_rp]} == 1 ]]; then
        SB_RESULT[7d]="SKIP (--no-rp)"
        SB_RESULT[7e]="SKIP (--no-rp)"
    else
        if check_rp_builds "$lib" "$cmake" "$arm" "$ninja"; then
            SB_RESULT[7d]=PASS
        else
            SB_RESULT[7d]=FAIL
            ok=0
        fi
        if [[ ${SB_OPT[with_host_tests]} == 0 ]]; then
            SB_RESULT[7e]="SKIP (no --with-host-tests)"
        elif check_rp_host_tests "$lib" "$cmake" "$ninja"; then
            SB_RESULT[7e]=PASS
        else
            SB_RESULT[7e]=FAIL
            ok=0
        fi
    fi
    if [[ ${SB_OPT[no_debug]} == 1 ]]; then
        SB_RESULT[7f]="SKIP (--no-debug)"
        SB_RESULT[7g]="SKIP (--no-debug)"
        SB_RESULT[7h]="SKIP (--no-debug)"
    else
        if check_openocd "${SB_STATE_VALUES[tool.openocd]:-}"; then
            SB_RESULT[7f]=PASS
        else
            SB_RESULT[7f]=FAIL
            ok=0
        fi
        # GDB only warns: the build does not need it
        if check_gdb "$arm/bin/arm-none-eabi-gdb"; then
            SB_RESULT[7g]=PASS
        else
            SB_RESULT[7g]="WARN (${SB_STATE_VALUES[gdb]})"
        fi
        if [[ $SB_PROBE_CHECK == 0 ]]; then
            SB_RESULT[7h]="SKIP (no --probe-check)"
        elif check_probe "${SB_STATE_VALUES[tool.openocd]:-}" "$lib" "$SB_PROBE_TARGET"; then
            SB_RESULT[7h]="PASS ($SB_PROBE_TARGET)"
        else
            SB_RESULT[7h]="FAIL ($SB_PROBE_TARGET)"
            ok=0
        fi
    fi
    if [[ ${SB_OPT[ide]:-none} == none ]]; then
        SB_RESULT[7i]="SKIP (--ide none)"
    elif check_ide "${SB_OPT[ide]}"; then
        SB_RESULT[7i]=PASS
    else
        SB_RESULT[7i]=FAIL
        ok=0
    fi
    if [[ ${SB_OPT[ide]:-none} != mcuxpresso ]]; then
        SB_RESULT[7j]="SKIP (no --ide mcuxpresso)"
    elif check_mcuxpresso_build; then
        SB_RESULT[7j]=PASS
    else
        SB_RESULT[7j]=FAIL
        ok=0
    fi
    write_env "$cmake" "$arm" "$ninja"
    if [[ $ok == 1 ]]; then
        SB_RESULT[7]=PASS
    else
        SB_RESULT[7]=FAIL
    fi
    write_report "$cmake" "$arm" "$ninja" "$lib"
    if [[ $ok == 0 ]]; then
        die 5 "build check failed, see $SB_REPORT and $SB_LOG"
    fi
}

# The numbers of steps as ranges, e.g. 0 1 2 5 -> 0-2, 5
step_ranges() {
    local out="" first="" last="" step
    for step in "$@" end; do
        if [[ -n $last && $step != end && $step == $((last + 1)) ]]; then
            last=$step
            continue
        fi
        if [[ -n $first ]]; then
            out+="${out:+, }$first"
            if [[ $last != "$first" ]]; then
                out+="-$last"
            fi
        fi
        first=$step
        last=$step
    done
    printf '%s\n' "$out"
}

# The last line of a run that passed; it names the steps of SB_SKIPPED, which an earlier run had done and this run
# did not check again
finish_line() {
    local count=${#SB_SKIPPED[@]}
    if ((count == 0)); then
        printf 'setup finished: all checks PASS\n'
    elif ((count == 1)); then
        printf 'setup finished: all checks PASS (step %s from an earlier run, not checked again; %s)\n' \
            "${SB_SKIPPED[0]}" "run with --restart to check it again"
    else
        printf 'setup finished: all checks PASS (steps %s from an earlier run, not checked again; %s)\n' \
            "$(step_ranges "${SB_SKIPPED[@]}")" "run with --restart to check them again"
    fi
}

# Step 5 done in an earlier run: names the MCUXpresso IDE that run set up (folder, version), or that it is gone
say_ide_of_earlier_run() {
    local dir=${SB_STATE_VALUES[tool.mcuxpresso]:-}
    if [[ ${SB_OPT[ide]:-} != mcuxpresso || -z $dir ]]; then
        return
    fi
    if [[ -x $dir/ide/mcuxpressoide ]]; then
        say "MCUXpresso IDE ${dir##*/mcuxpressoide-} in $dir (installed ${SB_STATE_VALUES[mcuxpresso.installed]:-?})," \
            "workspace $SB_ROOT/workspace/mcuxpresso-ws"
    else
        warn "the MCUXpresso IDE of the earlier run is gone ($dir/ide/mcuxpressoide); --restart sets it up again"
    fi
}

# Ctrl+C (INT) or kill (TERM): notes the step in setup.log and ends with 128 + signal number; the next start continues
# at the first open step as after any other stop
on_signal() {
    trap - INT TERM
    say "interrupted in step $SB_STEP ($1); start the script again to continue"
    exit "$2"
}

main() {
    local step line
    parse_args "$@"
    cd -- "$SB_ROOT"
    log_line "=== selfbus-setup.sh $* (folder $SB_ROOT)"
    trap 'on_signal INT 130' INT
    trap 'on_signal TERM 143' TERM
    if [[ $SB_DRY_RUN == 1 ]]; then
        say "dry run: only the plan, nothing is downloaded or written except setup.log"
    fi
    if [[ $SB_RESUME == 1 && $SB_RESTART == 1 ]]; then
        die 2 "--resume continues the earlier run, --restart starts again: choose one"
    fi
    if [[ $SB_RESUME == 1 && ! -f $SB_STATE ]]; then
        die 2 "--resume: there is no earlier run in $SB_ROOT ($SB_STATE is missing); start without --resume"
    fi
    # Before --restart moves the state: a stop for the earlier layout changes nothing
    check_old_layout
    if [[ -f $SB_STATE && $SB_RESTART == 1 ]]; then
        if [[ $SB_DRY_RUN == 0 ]]; then
            mv -f -- "$SB_STATE" "$SB_STATE.old"
        fi
        say "restart: the earlier state is not used (repositories and tools stay)"
    else
        load_state
        merge_state_options
        if [[ $SB_DONE != " " ]]; then
            say "continuing an earlier run, done steps:$SB_DONE"
        fi
    fi
    check_mcuxpresso_not_yes
    if [[ $SB_PROBE_CHECK == 1 && ${SB_OPT[no_debug]} == 1 ]]; then
        die 2 "--probe-check needs the debug tools, it does not work with --no-debug"
    fi
    choose_probe_target
    for step in "${SB_STEPS[@]}"; do
        SB_STEP=$step
        if step_done "$step"; then
            say "done in an earlier run"
            SB_SKIPPED+=("$step")
            if [[ $step == 5 ]]; then
                say_ide_of_earlier_run
            fi
            # The probe check after a finished setup: only (h)
            if [[ $step == 7 && $SB_PROBE_CHECK == 1 && $SB_DRY_RUN == 0 ]]; then
                save_state
                if ! check_probe "${SB_STATE_VALUES[tool.openocd]:-}" "$(lib_dir)" "$SB_PROBE_TARGET"; then
                    die 5 "probe check failed, see $SB_LOG"
                fi
            fi
        else
            "step_$step"
            SB_RESULT[$step]=PASS
            mark_done "$step"
        fi
        # 4b stops inside step 4 after the Pico SDK; when step 4 does not get there (--no-rp, done earlier, dry run
        # without pins) it stops here after step 4
        if [[ $SB_STOP_AFTER == "$step" || ( $SB_STOP_AFTER == 4b && $step == 4 ) ]]; then
            say "stopped after step $step (--stop-after $SB_STOP_AFTER)"
            exit 0
        fi
    done
    SB_STEP="-"
    if [[ $SB_DRY_RUN == 1 ]]; then
        say "dry run finished"
    else
        say "$(finish_line)"
        while IFS= read -r line; do
            say "$line"
        done < <(final_hints)
    fi
}

# Testhook: the tests source this file to call single functions
if [[ ${BASH_SOURCE[0]} == "$0" ]]; then
    main "$@"
fi
