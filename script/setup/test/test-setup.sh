#!/usr/bin/env bash
# Offline tests of script/setup/selfbus-setup.sh: no network, no sudo, no build. The environment of the script is
# set with its test hooks (SB_SETUP_*), the repositories are local fixtures.
#
# Usage: bash script/setup/test/test-setup.sh [work folder]
# The work folder (default: a new folder from mktemp) gets one subfolder per test, its name contains a space.

set -euo pipefail

SETUP="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)/selfbus-setup.sh"
WORK=${1:-$(mktemp -d)}
mkdir -p -- "$WORK"
WORK="$(cd -- "$WORK" && pwd -P)"
PASSED=0
FAILED=0
CASE=""
OUT=""
RC=0

export SB_SETUP_ARCH=x86_64
export SB_SETUP_FAKE_NET=ok
export SB_SETUP_FAKE_FREE_KB=$((50 * 1024 * 1024))
export SB_SETUP_FAKE_CMAKE_VERSION=3.28.3
export SB_SETUP_FAKE_APT_CMAKE_VERSION=3.25.1
export SB_SETUP_FAKE_INSTALLED_PKGS="git curl ca-certificates xz-utils unzip tar coreutils build-essential"
# No test may reach the network: a CMake download goes to a file:// address that does not exist
export SB_SETUP_FAKE_CMAKE_BASE_URL="file:///nonexistent-sb-setup-test"
GIT=(git -c user.name=test -c user.email=test@example.invalid -c init.defaultBranch=main -c core.autocrlf=false)

pass() {
    PASSED=$((PASSED + 1))
    printf 'PASS  %s\n' "$CASE"
}

fail() {
    FAILED=$((FAILED + 1))
    printf 'FAIL  %s: %s\n' "$CASE" "$*"
    if [[ -n $OUT && -f $OUT ]]; then
        sed 's/^/      | /' "$OUT" | tail -n 15
    fi
}

# Starts a test: a new folder "<n> <name>" with a copy of the setup script
start() {
    CASE=$1
    DIR="$WORK/$(printf '%02d' $((PASSED + FAILED + 1))) ${1// /-} with space"
    rm -rf -- "$DIR"
    mkdir -p -- "$DIR"
    cp -- "$SETUP" "$DIR/selfbus-setup.sh"
    OUT="$DIR.out"
}

# Runs the copy of the script in DIR; output in OUT, exit code in RC
run() {
    RC=0
    bash "$DIR/selfbus-setup.sh" "$@" > "$OUT" 2>&1 < /dev/null || RC=$?
}

# Like run, with standard input from the first argument
run_input() {
    local input=$1
    shift
    RC=0
    printf '%b' "$input" | bash "$DIR/selfbus-setup.sh" "$@" > "$OUT" 2>&1 || RC=$?
}

expect() {
    local rc=$1 text=$2
    if [[ $RC != "$rc" ]]; then
        fail "exit code $RC, expected $rc"
    elif [[ -n $text ]] && ! grep -qF -- "$text" "$OUT"; then
        fail "output lacks '$text'"
    else
        pass
    fi
}

os_release() {
    local file="$WORK/os-release $1"
    case $1 in
        ubuntu) printf 'PRETTY_NAME="Ubuntu 24.04.1 LTS"\nNAME="Ubuntu"\nVERSION_ID="24.04"\nID=ubuntu\n' > "$file" ;;
        debian) printf 'PRETTY_NAME="Debian GNU/Linux 12 (bookworm)"\nVERSION_ID="12"\nID=debian\r\n' > "$file" ;;
        fedora) printf 'NAME="Fedora Linux"\nVERSION_ID=40\nID=fedora\nPRETTY_NAME="Fedora Linux 40"\n' > "$file" ;;
        missing) rm -f -- "$file" ;;
    esac
    printf '%s\n' "$file"
}

# Fixtures: a library with script/tool-pins.txt on branch work and apps with a submodule software-arm-lib
make_fixtures() {
    local base="$WORK/fixture repos" lib_hash
    FIX_LIB="$base/lib"
    FIX_APPS="$base/apps"
    FIX_CMAKE="$base/cmake files"
    # file:// URL of FIX_CMAKE; Git Bash on Windows (only for the offline tests there) needs the drive letter
    FIX_CMAKE_URL=$FIX_CMAKE
    if command -v cygpath > /dev/null 2>&1; then
        FIX_CMAKE_URL="/$(cygpath -m -- "$FIX_CMAKE")"
    fi
    FIX_CMAKE_URL="file://${FIX_CMAKE_URL// /%20}"
    if [[ -d $base ]]; then
        return
    fi
    mkdir -p -- "$FIX_LIB/script" "$FIX_APPS/actuators/outputs/out8-bcu1" "$FIX_CMAKE/cmake-9.9.9-linux-x86_64/bin"
    printf '#!/bin/sh\necho "cmake version 9.9.9"\n' > "$FIX_CMAKE/cmake-9.9.9-linux-x86_64/bin/cmake"
    chmod +x "$FIX_CMAKE/cmake-9.9.9-linux-x86_64/bin/cmake"
    tar -czf "$FIX_CMAKE/cmake-9.9.9-linux-x86_64.tar.gz" -C "$FIX_CMAKE" cmake-9.9.9-linux-x86_64
    FIX_CMAKE_SHA=$(sha256sum -- "$FIX_CMAKE/cmake-9.9.9-linux-x86_64.tar.gz")
    FIX_CMAKE_SHA=${FIX_CMAKE_SHA%% *}
    {
        printf '# test pins\nNINJA_VERSION=1.12.1\nARM_GNU_VERSION=14.2.rel1\nCMAKE_VERSION=9.9.9\n'
        printf 'CMAKE_BASE_URL=https://example.invalid/v9.9.9\n'
        printf 'CMAKE_LINUX_X86_64_FILE=cmake-9.9.9-linux-x86_64.tar.gz\n'
        printf 'CMAKE_LINUX_X86_64_SHA256=%s\n' "$FIX_CMAKE_SHA"
    } > "$FIX_LIB/script/tool-pins.txt"
    "${GIT[@]}" -C "$FIX_LIB" init -q
    "${GIT[@]}" -C "$FIX_LIB" add -A
    "${GIT[@]}" -C "$FIX_LIB" commit -q -m lib
    "${GIT[@]}" -C "$FIX_LIB" branch -q work
    lib_hash=$("${GIT[@]}" -C "$FIX_LIB" rev-parse HEAD)
    printf '[submodule "software-arm-lib"]\n\tpath = software-arm-lib\n\turl = https://example.invalid/lib.git\n' \
        > "$FIX_APPS/.gitmodules"
    printf '{}\n' > "$FIX_APPS/actuators/outputs/out8-bcu1/CMakePresets.json"
    "${GIT[@]}" -C "$FIX_APPS" init -q
    "${GIT[@]}" -C "$FIX_APPS" add -A
    "${GIT[@]}" -C "$FIX_APPS" update-index --add --cacheinfo "160000,$lib_hash,software-arm-lib"
    "${GIT[@]}" -C "$FIX_APPS" commit -q -m apps
    "${GIT[@]}" -C "$FIX_APPS" branch -q work
}

EIGEN=()
eigen_args() {
    make_fixtures
    EIGEN=(--profile eigen --lib-url "$FIX_LIB" --lib-branch work --apps-url "$FIX_APPS" --apps-branch work)
}

# Files in DIR besides the script, sorted
files_in_dir() {
    (cd -- "$DIR" && ls -A | grep -vx 'selfbus-setup.sh' | tr '\n' ' ')
}

export SB_SETUP_OS_RELEASE
SB_SETUP_OS_RELEASE=$(os_release ubuntu)

printf 'Work folder: %s\n' "$WORK"

# Options and profiles
start "help"
run --help
expect 0 "--profile <name>"

start "unknown option"
run --nonsense
expect 2 "unknown option --nonsense"

start "unknown profile"
run --yes --dry-run --profile other
expect 2 "unknown profile 'other'"

start "lib url only with eigen"
run --yes --dry-run --profile forks --lib-url /x
expect 2 "--lib-url is only used with --profile eigen"

start "eigen needs all urls with yes"
run --yes --dry-run --profile eigen --lib-url /x
expect 2 "the profile eigen needs --lib-branch"

start "lib url implies eigen"
eigen_args
run --yes --dry-run --lib-url "$FIX_LIB" --lib-branch work --apps-url "$FIX_APPS" --apps-branch work
expect 0 "profile eigen, layout submodule"

start "default profile forks"
run --yes --dry-run
expect 0 "https://github.com/Doumanix/software-arm-lib.git (RP235x-compatibility)"

start "profile selfbus warns"
run --yes --dry-run --profile selfbus
expect 0 "may not contain script/build-lpc.cmake"

start "profile darthyson branches"
run --yes --dry-run --profile darthyson
expect 0 "software-arm-incubation.git (dev/apps-lib-refactor)"

start "interactive profile choice"
run_input 'selfbus\n' --dry-run
expect 0 "https://github.com/selfbus/software-arm-lib.git (main)"

start "interactive enter takes forks"
run_input '\n' --dry-run
expect 0 "profile forks"

start "stop-after needs a step"
run --yes --dry-run --stop-after 9
expect 2 "--stop-after needs a step"

# os-release and architecture
start "ubuntu 24.04 supported"
run --yes --dry-run
expect 0 "Ubuntu 24.04.1 LTS: supported"

start "debian 12 supported (CRLF)"
SB_SETUP_OS_RELEASE=$(os_release debian) run --yes --dry-run
expect 0 "Debian GNU/Linux 12 (bookworm): supported"

start "fedora stops with yes"
SB_SETUP_OS_RELEASE=$(os_release fedora) run --yes --dry-run
expect 2 "Fedora Linux 40 is not tested"

start "fedora with force-distro"
SB_SETUP_OS_RELEASE=$(os_release fedora) run --yes --dry-run --force-distro
expect 0 "continuing because of --force-distro"

start "fedora interactive yes"
SB_SETUP_OS_RELEASE=$(os_release fedora) run_input 'y\n\n' --dry-run
expect 0 "dry run finished"

start "missing os-release"
SB_SETUP_OS_RELEASE=$(os_release missing) run --yes --dry-run
expect 2 "unknown distribution"

start "aarch64 stops"
SB_SETUP_ARCH=aarch64 run --yes --dry-run
expect 2 "architecture aarch64 is not supported: script/build-lpc.cmake has no pinned"

start "too little space"
SB_SETUP_FAKE_FREE_KB=1000 run --yes --dry-run
expect 2 "GB are needed"

start "no network with forks"
SB_SETUP_FAKE_NET=fail run --yes --dry-run
expect 2 "github.com is not reachable"

start "no network with local eigen"
eigen_args
SB_SETUP_FAKE_NET=fail run --yes --dry-run "${EIGEN[@]}"
expect 0 "do not need it"

start "no network with file urls"
SB_SETUP_FAKE_NET=fail run --yes --dry-run --profile eigen --lib-url file:///x/lib --lib-branch work \
    --apps-url file:///x/apps --apps-branch work
expect 0 "do not need it"

start "no network with one remote url"
SB_SETUP_FAKE_NET=fail run --yes --dry-run --profile eigen --lib-url file:///x/lib --lib-branch work \
    --apps-url https://example.invalid/apps.git --apps-branch work
expect 2 "github.com is not reachable"

# CMake version
CASE="version_ge"
if (
    # shellcheck source=../selfbus-setup.sh
    source "$SETUP"
    ! version_ge 3.25 3.28 && ! version_ge 3.25.1 3.28 && version_ge 3.28.3 3.28 && version_ge 3.31.8 3.28 &&
        version_ge 4.1 3.28 && version_ge 4.1.0-rc1 3.28 && version_ge 3.28 3.28 && ! version_ge 3.9 3.28 &&
        version_ge 3.100 3.28
); then pass; else fail "wrong comparison"; fi

for version in 3.25.1 3.28.3 3.31.8 4.1.2 none; do
    start "system cmake $version"
    SB_SETUP_FAKE_CMAKE_VERSION=$version run --yes --dry-run
    case $version in
        3.25.1 | none) expect 0 "step 4 downloads CMake" ;;
        *) expect 0 "system CMake $version is used" ;;
    esac
done

start "cmake 3.25 but apt offers 3.28"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 SB_SETUP_FAKE_APT_CMAKE_VERSION=3.28.3 run --yes --dry-run
expect 0 "missing packages: cmake"

# Packages
start "missing packages without sudo"
SB_SETUP_FAKE_INSTALLED_PKGS="git curl" run --yes --stop-after 2 --dry-run
expect 0 "plan: offer sudo apt-get install -y ca-certificates xz-utils unzip tar coreutils"

start "missing packages end cleanly"
SB_SETUP_FAKE_INSTALLED_PKGS="git curl tar coreutils" run --yes --profile forks
if [[ $RC == 3 ]] && grep -qF "sudo apt-get install -y ca-certificates xz-utils unzip" "$OUT" &&
   grep -qx 'done=1' "$DIR/setup-state.txt" && ! grep -qx 'done=2' "$DIR/setup-state.txt"; then
    pass
else
    fail "exit code $RC or state wrong"
fi

# Stubs for sudo and apt-get that only leave a marker
make_sudo_stubs() {
    mkdir -p -- "$DIR/stub bin"
    printf '#!/bin/sh\necho "$0 $*" >> "%s/sudo-marker"\n' "$DIR" > "$DIR/stub bin/sudo"
    cp -- "$DIR/stub bin/sudo" "$DIR/stub bin/apt-get"
    chmod +x "$DIR/stub bin/sudo" "$DIR/stub bin/apt-get"
}

start "no sudo without an answer"
make_sudo_stubs
PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_INSTALLED_PKGS="git curl" run --profile forks
if [[ $RC == 3 && ! -e $DIR/sudo-marker ]] && grep -qF "no answer, taken as no" "$OUT" &&
   grep -qF "sudo apt-get install -y ca-certificates" "$OUT"; then
    pass
else
    fail "exit code $RC or sudo was called"
fi

start "sudo after yes"
make_sudo_stubs
PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_INSTALLED_PKGS="git curl" run_input 'y\n' --profile forks --stop-after 2
if [[ $RC == 0 ]] && grep -qF "install -y -- ca-certificates" "$DIR/sudo-marker"; then
    pass
else
    fail "exit code $RC or sudo not called"
fi

start "untested distribution without an answer"
SB_SETUP_OS_RELEASE=$(os_release fedora) run --dry-run
expect 2 "no answer, taken as no"

start "host tests need build-essential"
SB_SETUP_FAKE_INSTALLED_PKGS="git curl ca-certificates xz-utils unzip tar coreutils" \
    run --yes --dry-run --with-host-tests
expect 0 "missing packages: build-essential"

# dry run
start "dry run writes only the log"
eigen_args
run --yes --dry-run "${EIGEN[@]}"
if [[ $RC == 0 && "$(files_in_dir)" == "setup.log " ]]; then pass; else fail "rc $RC, files: $(files_in_dir)"; fi

# Repositories, state and resume
start "clone until step 3"
eigen_args
run --yes --stop-after 3 "${EIGEN[@]}"
lib="$DIR/repos/software-arm-incubation/software-arm-lib"
if [[ $RC == 0 && -f $lib/script/tool-pins.txt ]] &&
   [[ "$(git -C "$lib" symbolic-ref --short HEAD)" == work ]] &&
   [[ "$(git -C "$DIR/repos/software-arm-incubation" config submodule.software-arm-lib.url)" -ef $FIX_LIB ]] &&
   grep -q '^hash.lib=[0-9a-f]\{40\}$' "$DIR/setup-state.txt" && grep -qx 'done=3' "$DIR/setup-state.txt" &&
   grep -q '\[3\] lib  [0-9a-f]\{40\} (work)' "$DIR/setup.log"; then
    pass
else
    fail "rc $RC or clone/state wrong"
fi
CLONED="$DIR"

start "resume skips done steps"
DIR="$CLONED"
OUT="$DIR.resume.out"
run --yes --stop-after 4
if [[ $RC == 0 ]] && grep -qF "continuing an earlier run, done steps: 0 1 2 3" "$OUT" &&
   grep -qF "[3] done in an earlier run" "$OUT" && grep -qF "[4] CMake 3.28.3 from the system" "$OUT" &&
   grep -qx 'done=4' "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

start "resume rejects other options"
DIR="$CLONED"
OUT="$DIR.conflict.out"
run --yes --stop-after 4 --profile eigen --lib-url "$FIX_LIB" --lib-branch other --apps-url "$FIX_APPS" \
    --apps-branch work
expect 2 "the earlier run used 'work'. Use --restart"

start "restart keeps repos"
DIR="$CLONED"
OUT="$DIR.restart.out"
run --yes --restart --stop-after 3 "${EIGEN[@]}"
if [[ $RC == 0 && -f $DIR/setup-state.txt.old ]] && grep -qF "[3] lib: existing clone kept" "$OUT" &&
   grep -qF "[3] apps: existing clone kept" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "existing clone with wrong remote"
eigen_args
mkdir -p -- "$DIR/repos"
git clone -q -- "$FIX_LIB" "$DIR/repos/software-arm-incubation"
before=$(git -C "$DIR/repos/software-arm-incubation" rev-parse HEAD)
run --yes --stop-after 3 "${EIGEN[@]}"
if [[ $RC == 4 ]] && grep -qF "Nothing changed" "$OUT" &&
   [[ "$(git -C "$DIR/repos/software-arm-incubation" rev-parse HEAD)" == "$before" ]] &&
   [[ "$(git -C "$DIR/repos/software-arm-incubation" status --porcelain)" == "" ]]; then
    pass
else
    fail "rc $RC"
fi

start "not empty folder is kept"
eigen_args
mkdir -p -- "$DIR/repos/software-arm-incubation"
printf 'mine\n' > "$DIR/repos/software-arm-incubation/file.txt"
run --yes --stop-after 3 "${EIGEN[@]}"
expect 4 "exists and is not empty"

start "dry run on existing clone"
DIR="$CLONED"
OUT="$DIR.dry.out"
run --yes --dry-run --restart "${EIGEN[@]}"
expect 0 "[3] lib: existing clone kept"

# CMake download (file://) and pins
start "cmake download with hash"
eigen_args
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 SB_SETUP_FAKE_CMAKE_BASE_URL="$FIX_CMAKE_URL" \
    run --yes --stop-after 4 "${EIGEN[@]}"
if [[ $RC == 0 && -x $DIR/tools/cmake-9.9.9/bin/cmake && -f $DIR/downloads/cmake-9.9.9-linux-x86_64.tar.gz ]] &&
   grep -qF "tool.cmake=$DIR/tools/cmake-9.9.9/bin/cmake" "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

start "cmake download wrong hash"
eigen_args
run --yes --stop-after 3 "${EIGEN[@]}"
lib="$DIR/repos/software-arm-incubation/software-arm-lib"
zeros=0000000000000000000000000000000000000000000000000000000000000000
sed -i "s/^CMAKE_LINUX_X86_64_SHA256=.*/CMAKE_LINUX_X86_64_SHA256=$zeros/" "$lib/script/tool-pins.txt"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 SB_SETUP_FAKE_CMAKE_BASE_URL="$FIX_CMAKE_URL" run --yes --stop-after 4
if [[ $RC == 2 && ! -e $DIR/tools/cmake-9.9.9 && ! -e $DIR/downloads/cmake-9.9.9-linux-x86_64.tar.gz ]] &&
   grep -qF "Nothing extracted" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "pins cmake url not https"
eigen_args
run --yes --stop-after 3 "${EIGEN[@]}"
lib="$DIR/repos/software-arm-incubation/software-arm-lib"
sed -i 's|^CMAKE_BASE_URL=https://|CMAKE_BASE_URL=http://|' "$lib/script/tool-pins.txt"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 run --yes --stop-after 4
if [[ $RC == 2 && ! -e $DIR/downloads ]] && grep -qF "CMAKE_BASE_URL must start with https://" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "pins cmake hash not hex"
eigen_args
run --yes --stop-after 3 "${EIGEN[@]}"
lib="$DIR/repos/software-arm-incubation/software-arm-lib"
sed -i 's/^CMAKE_LINUX_X86_64_SHA256=.*/CMAKE_LINUX_X86_64_SHA256=ABC/' "$lib/script/tool-pins.txt"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 run --yes --stop-after 4
if [[ $RC == 2 && ! -e $DIR/downloads ]] && grep -qF "is not a SHA-256" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "pins duplicate key"
eigen_args
run --yes --stop-after 3 "${EIGEN[@]}"
printf 'CMAKE_VERSION=1\n' >> "$DIR/repos/software-arm-incubation/software-arm-lib/script/tool-pins.txt"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 run --yes --stop-after 4
expect 2 "duplicate key CMAKE_VERSION"

start "no download and old cmake"
eigen_args
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 run --yes --stop-after 4 --no-download "${EIGEN[@]}"
expect 2 "--no-download is set"

# Steps 0-4 with the system CMake of the hook, then a stub CMake that leaves a marker with its arguments and environment
setup_fake_cmake() {
    eigen_args
    run --yes --stop-after 4 "${EIGEN[@]}"
    printf '#!/bin/sh\necho "args: $*" >> "%s/cmake-marker"\necho "ARM_TOOLCHAIN_PATH=${ARM_TOOLCHAIN_PATH-unset}' \
        "$DIR" > "$DIR/fake-cmake"
    printf ' SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH-unset}" >> "%s/cmake-marker"\n' "$DIR" >> "$DIR/fake-cmake"
    chmod +x "$DIR/fake-cmake"
    if grep -q '^tool.cmake=' "$DIR/setup-state.txt"; then
        sed -i "s|^tool.cmake=.*|tool.cmake=$DIR/fake-cmake|" "$DIR/setup-state.txt"
    fi
    OUT="$DIR.step7.out"
}

start "build check reports missing build-lpc.cmake"
setup_fake_cmake
run --yes
if [[ $RC == 5 ]] && grep -qF "args: --version" "$DIR/cmake-marker" && ! grep -qF -- "-P " "$DIR/cmake-marker" &&
   grep -qF "(a) FAIL: no script/build-lpc.cmake" "$OUT" &&
   grep -qF "7a  FAIL" "$DIR/setup-report.txt" && grep -qF "Profile: eigen" "$DIR/setup-report.txt" &&
   grep -qF "tool.cmake=$DIR/fake-cmake" "$DIR/setup-state.txt" &&
   [[ -f $DIR/selfbus-env.sh ]] && bash -n "$DIR/selfbus-env.sh"; then
    pass
else
    fail "rc $RC"
fi

start "build check calls build-lpc.cmake"
setup_fake_cmake
printf '# stub\n' > "$DIR/repos/software-arm-incubation/software-arm-lib/script/build-lpc.cmake"
ARM_TOOLCHAIN_PATH=/foreign/gcc run --yes
if [[ $RC == 5 ]] && grep -qF "(a) PASS" "$OUT" && grep -qF "7a  PASS" "$DIR/setup-report.txt" &&
   grep -qF "args: -DCMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH=OFF -DCMAKE_FIND_USE_CMAKE_SYSTEM_PATH=OFF" \
       "$DIR/cmake-marker" &&
   grep -qF -- "-DCMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH=OFF -P script/build-lpc.cmake" "$DIR/cmake-marker" &&
   grep -qF "ARM_TOOLCHAIN_PATH=unset SOURCE_DATE_EPOCH=1735689600" "$DIR/cmake-marker" &&
   grep -qF "(b) FAIL: no Arm GNU Toolchain" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

printf '\n%d passed, %d failed\n' "$PASSED" "$FAILED"
((FAILED == 0))
