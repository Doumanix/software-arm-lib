#!/usr/bin/env bash
# Offline tests of script/setup/selfbus-setup.sh: no network, no sudo, no build. The environment of the script is
# set with its test hooks (SB_SETUP_*), the repositories are local fixtures.
#
# Usage: bash script/setup/test/test-setup.sh [--keep] [work folder] [--keep]
# The work folder (default: a new folder from mktemp) gets one subfolder per test, its name contains a space; other
# files in it stay. After a run without a failed test the tests remove what they created in the work folder (the
# folders of the tests, their outputs and the files of the list FIXED_NAMES); a fixed name or an output that is there
# before the run stays with its content. The work folder itself is removed if they created it and it is empty then,
# otherwise a line says that it stays. After a failed test, or with --keep, everything stays; after an abort too.
# The symbolic links of a test are always removed after the test (never their targets).

set -euo pipefail

SETUP="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)/selfbus-setup.sh"
KEEP=0
WORK=""
for arg in "$@"; do
    case $arg in
        --keep) KEEP=1 ;;
        *)
            if [[ -n $WORK ]]; then
                printf 'usage: test-setup.sh [--keep] [work folder]\n' >&2
                exit 2
            fi
            WORK=$arg
            ;;
    esac
done
WORK_CREATED=0
if [[ -z $WORK ]]; then
    WORK=$(mktemp -d)
    WORK_CREATED=1
elif [[ ! -e $WORK ]]; then
    WORK_CREATED=1
fi
mkdir -p -- "$WORK"
WORK="$(cd -- "$WORK" && pwd -P)"
# Files and folders in WORK with fixed names that the tests create, and the folders of the tests (start); removed
# after a run without a failed test. A fixed name or an output (*.out) that is there before the run stays.
FIXED_NAMES=("stub tools" "udev rules.d" "fixture repos" "ide-pins.out" "ide pins.txt" "mcuxpresso-pins.out"
             "mcuxpresso pins.txt" "valid.json" "comment.json" "os-release ubuntu" "os-release ubuntu26"
             "os-release debian" "os-release fedora")
CREATED=()
BEFORE=()
for name in "${FIXED_NAMES[@]}"; do
    if [[ -e $WORK/$name || -L $WORK/$name ]]; then
        BEFORE+=("$WORK/$name")
    else
        CREATED+=("$name")
    fi
done
declare -A OUT_BEFORE=()
while IFS= read -r -d '' path; do
    OUT_BEFORE[$path]=1
done < <(find "$WORK" -maxdepth 4 -name '*.out' -print0)
CASE_DIRS=()
# What a failed test leaves to look at: its folder, else its output, else a line without a path
FAILED_KEPT=()
STARTED_CASE=""
REMOVE_ATTEMPTS=10
PASSED=0
FAILED=0
SKIPPED=0
CASE=""
OUT=""
RC=0

export SB_SETUP_ARCH=x86_64
export SB_SETUP_FAKE_NET=ok
export SB_SETUP_FAKE_FREE_KB=$((50 * 1024 * 1024))
export SB_SETUP_FAKE_USR_LOCAL_FREE_KB=$((50 * 1024 * 1024))
# The udev rule and the groups of the user come from hooks, not from the system: no rule installed, not in plugdev
# and dialout
export SB_SETUP_FAKE_UDEV_RULES_DIR="$WORK/udev rules.d"
export SB_SETUP_FAKE_GROUPS="users"
export SB_SETUP_FAKE_CMAKE_VERSION=3.28.3
export SB_SETUP_FAKE_APT_CMAKE_VERSION=3.25.1
export SB_SETUP_FAKE_INSTALLED_PKGS="git curl ca-certificates xz-utils unzip tar coreutils build-essential"
USB_PKGS="libusb-1.0-0-dev pkg-config"
# No test may reach the network: a CMake or Ninja download goes to a file:// address that does not exist, the Pico SDK,
# picotool, OpenOCD, VS Code and its extensions come from the fixtures (make_fixtures)
export SB_SETUP_FAKE_CMAKE_BASE_URL="file:///nonexistent-sb-setup-test"
export SB_SETUP_FAKE_NINJA_BASE_URL="file:///nonexistent-sb-setup-test"
export SB_SETUP_FAKE_PICO_SDK_GIT_URL="/nonexistent-sb-setup-test"
export SB_SETUP_FAKE_PICOTOOL_GIT_URL="/nonexistent-sb-setup-test"
export SB_SETUP_FAKE_OPENOCD_BASE_URL="file:///nonexistent-sb-setup-test"
export SB_SETUP_FAKE_VSCODE_BASE_URL="file:///nonexistent-sb-setup-test"
export SB_SETUP_FAKE_VSCODE_EXT_BASE_URL="file:///nonexistent-sb-setup-test"
export SB_SETUP_FAKE_CLION_BASE_URL="file:///nonexistent-sb-setup-test"
GIT=(git -c user.name=test -c user.email=test@example.invalid -c init.defaultBranch=main -c core.autocrlf=false)

# Stubs in PATH: ninja, and cmake for the picotool build. The stub cmake writes its arguments and the ninja it finds in
# PATH to picotool-cmake.log in the setup folder and installs an empty picotoolConfig.cmake and a picotool stub.
STUBS="$WORK/stub tools"
mkdir -p -- "$STUBS"
cat > "$STUBS/cmake" <<'EOF'
#!/bin/sh
case $1 in
    --version) echo "cmake version 3.28.3"; exit 0 ;;
    -S) build=$4 ;;
    *) build=$2 ;;
esac
log="$(dirname "$(dirname "$build")")/picotool-cmake.log"
echo "$*" >> "$log"
echo "ninja in PATH: $(command -v ninja || echo none)" >> "$log"
case $1 in
    -S)
        # Test of an interruption: tell the test that the build runs, then wait
        if [ -n "${SB_TEST_CMAKE_SLEEP:-}" ]; then
            : > "$log.waiting"
            sleep "$SB_TEST_CMAKE_SLEEP"
        fi
        mkdir -p "$build"
        for arg in "$@"; do
            case $arg in -DCMAKE_INSTALL_PREFIX=*) echo "${arg#-DCMAKE_INSTALL_PREFIX=}" > "$build/prefix" ;; esac
        done
        ;;
    --install)
        prefix=$(cat "$build/prefix")
        mkdir -p "$prefix/lib/cmake/picotool"
        : > "$prefix/lib/cmake/picotool/picotoolConfig.cmake"
        mkdir -p "$prefix/bin"
        printf '#!/bin/sh\n' > "$prefix/bin/picotool"
        chmod +x "$prefix/bin/picotool"
        ;;
esac
EOF
printf '#!/bin/sh\necho 1.12.1\n' > "$STUBS/ninja"
chmod +x "$STUBS/cmake" "$STUBS/ninja"
# Step 7 checks the workspace JSON with python3 -c <program> <file> ...; without python3 (Git Bash on Windows) a stub
# checks the files with Node.js instead
if ! command -v python3 > /dev/null 2>&1 && command -v node > /dev/null 2>&1; then
    cat > "$STUBS/python3" <<'EOF'
#!/bin/sh
shift 2
exec node -e 'for (const f of process.argv.slice(1)) {
    try {
        JSON.parse(require("fs").readFileSync(f, "utf8"));
    } catch (e) {
        console.error(f + ": " + e.message);
        process.exit(1);
    }
}' "$@"
EOF
    chmod +x "$STUBS/python3"
fi
export PATH="$STUBS:$PATH"

pass() {
    PASSED=$((PASSED + 1))
    printf 'PASS  %s\n' "$CASE"
}

# A case that cannot run on this system (e.g. no symbolic links in Git Bash on Windows)
skip() {
    SKIPPED=$((SKIPPED + 1))
    printf 'SKIP  %s: %s\n' "$CASE" "$*"
}

fail() {
    FAILED=$((FAILED + 1))
    if [[ $CASE == "$STARTED_CASE" ]]; then
        FAILED_KEPT+=("kept the failed test $DIR")
    elif [[ -n $OUT ]]; then
        FAILED_KEPT+=("kept the output of the failed test $OUT")
    else
        FAILED_KEPT+=("the failed test $CASE has no folder or output of its own")
    fi
    printf 'FAIL  %s: %s\n' "$CASE" "$*"
    if [[ -n $OUT && -f $OUT ]]; then
        sed 's/^/      | /' "$OUT" | tail -n 15
    fi
}

# Starts a test: a new folder "<n> <name>" with a copy of the setup script; its outputs are <folder>.out and
# <folder>.<name>.out
start() {
    CASE=$1
    STARTED_CASE=$1
    DIR="$WORK/$(printf '%02d' $((PASSED + FAILED + SKIPPED + 1))) ${1// /-} with space"
    # A test name with / gives a folder in a new folder: that one is created by the run too
    local top=${DIR#"$WORK/"}
    top="$WORK/${top%%/*}"
    if [[ $top != "$DIR" && ! -e $top ]]; then
        CASE_DIRS+=("$top")
    fi
    CASE_DIRS+=("$DIR")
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

# True if all files are valid JSON without comments (Node.js or Python 3, whichever is there)
json_valid() {
    if command -v node > /dev/null 2>&1; then
        # shellcheck disable=SC2016
        node -e 'for (const f of process.argv.slice(1)) JSON.parse(require("fs").readFileSync(f, "utf8"))' "$@"
    elif command -v python3 > /dev/null 2>&1; then
        python3 -c 'import json, sys
for f in sys.argv[1:]:
    json.load(open(f, encoding="utf-8"))' "$@"
    else
        printf 'no JSON parser (node or python3)\n' >&2
        return 1
    fi
}

os_release() {
    local file="$WORK/os-release $1"
    case $1 in
        ubuntu) printf 'PRETTY_NAME="Ubuntu 24.04.1 LTS"\nNAME="Ubuntu"\nVERSION_ID="24.04"\nID=ubuntu\n' > "$file" ;;
        ubuntu26) printf 'PRETTY_NAME="Ubuntu 26.04.1 LTS"\nNAME="Ubuntu"\nVERSION_ID="26.04"\nID=ubuntu\n' > "$file" ;;
        debian) printf 'PRETTY_NAME="Debian GNU/Linux 12 (bookworm)"\nVERSION_ID="12"\nID=debian\r\n' > "$file" ;;
        fedora) printf 'NAME="Fedora Linux"\nVERSION_ID=40\nID=fedora\nPRETTY_NAME="Fedora Linux 40"\n' > "$file" ;;
        missing) rm -f -- "$file" ;;
    esac
    printf '%s\n' "$file"
}

# file:// URL of a local path; Git Bash on Windows (only for the offline tests there) needs the drive letter
file_url() {
    local path=$1
    if command -v cygpath > /dev/null 2>&1; then
        path="/$(cygpath -m -- "$path")"
    fi
    printf 'file://%s\n' "${path// /%20}"
}

# A Git repository <dir> with one commit and the tag 2.2.0; prints the commit
make_tagged_repo() {
    mkdir -p -- "$1"
    printf 'fixture\n' > "$1/README"
    "${GIT[@]}" -C "$1" init -q
    "${GIT[@]}" -C "$1" add -A
    "${GIT[@]}" -C "$1" commit -q -m fixture
    "${GIT[@]}" -C "$1" tag 2.2.0
    "${GIT[@]}" -C "$1" rev-parse HEAD
}

# <sha256sum output>: only the hash
hash_of() {
    local line
    line=$(sha256sum -- "$1")
    printf '%s\n' "${line%% *}"
}

# VS Code 1.99.0 (commit c...c) in <dir>: its stub bin/code works only in portable mode (data/ next to bin/), keeps the
# installed extensions in data/extensions.txt and writes the arguments of a start and SB_TEST_ENV to data/start.log
# (the starter test sets SB_TEST_ENV in selfbus-env.sh). Two extensions in
# <dir>/vsix, a VSIX stub contains "<id>@<version>": test.dep and test.main, which needs test.dep. Prints the pins.
make_vscode_fixture() {
    local dir=$1 top="$1/VSCode-linux-x64" commit
    commit=$(printf 'c%.0s' {1..40})
    mkdir -p -- "$top/bin" "$dir/vsix"
    cat > "$top/bin/code" <<EOF
#!/bin/sh
root=\$(cd "\$(dirname "\$0")/.." && pwd)
case \$1 in
    --version) printf '1.99.0\n$commit\nx64\n' ;;
    --list-extensions) cat "\$root/data/extensions.txt" 2>/dev/null ;;
    --install-extension)
        if [ ! -d "\$root/data" ]; then echo "no portable mode: \$root/data missing" >&2; exit 1; fi
        if [ "\$(cat "\$2")" = test.main@2.0.0 ] && ! grep -qx test.dep@1.0.0 "\$root/data/extensions.txt"; then
            echo "test.dep missing, would go to the Marketplace" >&2; exit 1
        fi
        cat "\$2" >> "\$root/data/extensions.txt" ;;
    *)
        for arg in "\$@"; do printf '%s\n' "\$arg"; done > "\$root/data/start.log"
        echo "env \${SB_TEST_ENV-unset}" >> "\$root/data/start.log" ;;
esac
EOF
    chmod +x "$top/bin/code"
    tar -czf "$dir/code-stable-x64-1.tar.gz" -C "$dir" VSCode-linux-x64
    printf 'test.dep@1.0.0\n' > "$dir/vsix/test.dep-1.0.0.vsix"
    printf 'test.main@2.0.0\n' > "$dir/vsix/test.main-2.0.0.vsix"
    printf 'VSCODE_VERSION=1.99.0\nVSCODE_COMMIT=%s\n' "$commit"
    printf 'VSCODE_BASE_URL=https://example.invalid/stable/%s\n' "$commit"
    printf 'VSCODE_LINUX_X86_64_FILE=code-stable-x64-1.tar.gz\n'
    printf 'VSCODE_LINUX_X86_64_SHA256=%s\n' "$(hash_of "$dir/code-stable-x64-1.tar.gz")"
    printf 'VSCODE_EXTENSIONS=DEP MAIN\n'
    printf 'VSCODE_EXT_DEP_ID=test.dep\nVSCODE_EXT_DEP_VERSION=1.0.0\n'
    printf 'VSCODE_EXT_DEP_BASE_URL=https://example.invalid/dep/1.0.0\n'
    printf 'VSCODE_EXT_DEP_LINUX_X86_64_FILE=test.dep-1.0.0.vsix\n'
    printf 'VSCODE_EXT_DEP_LINUX_X86_64_SHA256=%s\n' "$(hash_of "$dir/vsix/test.dep-1.0.0.vsix")"
    printf 'VSCODE_EXT_MAIN_ID=test.main\nVSCODE_EXT_MAIN_VERSION=2.0.0\n'
    printf 'VSCODE_EXT_MAIN_BASE_URL=https://example.invalid/main/2.0.0\n'
    printf 'VSCODE_EXT_MAIN_LINUX_X86_64_FILE=test.main-2.0.0.vsix\n'
    printf 'VSCODE_EXT_MAIN_LINUX_X86_64_SHA256=%s\n' "$(hash_of "$dir/vsix/test.main-2.0.0.vsix")"
    printf 'VSCODE_EXT_MAIN_DEPENDS=DEP\n'
}

# CLion 9.9.9 in <dir>: its stub bin/clion.sh writes the arguments of a start and SB_TEST_ENV to start.log next to
# bin/. Prints the pins.
make_clion_fixture() {
    local dir=$1 top="$1/clion-9.9.9"
    mkdir -p -- "$top/bin"
    cat > "$top/bin/clion.sh" <<'EOF'
#!/bin/sh
log="$(dirname "$0")/../start.log"
case $1 in
    --version) printf 'CLion 9.9.9\nBuild #CL-999.1\n' ;;
    *)
        for arg in "$@"; do printf '%s\n' "$arg"; done > "$log"
        echo "env ${SB_TEST_ENV-unset}" >> "$log" ;;
esac
EOF
    chmod +x "$top/bin/clion.sh"
    tar -czf "$dir/CLion-9.9.9.tar.gz" -C "$dir" clion-9.9.9
    printf 'CLION_VERSION=9.9.9\nCLION_BASE_URL=https://example.invalid/cpp\n'
    printf 'CLION_LINUX_X86_64_FILE=CLion-9.9.9.tar.gz\n'
    printf 'CLION_LINUX_X86_64_SHA256=%s\n' "$(hash_of "$dir/CLion-9.9.9.tar.gz")"
}

# A dummy of the MCUXpresso installer in <dir>, never the file of NXP. It writes to installer.log in
# SB_SETUP_FAKE_USR_LOCAL how it was started and what it got as input, then installs the IDE stub
# <dir>/mcuxpressoide as ide/mcuxpressoide of mcuxpressoide-25.6.136 there (no ide/mcuxpressoidec, as on Linux); with
# SB_TEST_LICENSE_DECLINED it installs nothing (license not accepted). Prints the pins with its size and SHA-256.
make_mcuxpresso_fixture() {
    local dir=$1 file="$1/mcuxpressoide-25.6.136.x86_64.deb.bin"
    mkdir -p -- "$dir"
    # The IDE stub notes each call and SWT_GTK3, UBUNTU_MENUPROXY in calls.log next to it. -import <dir> registers the
    # project of <dir>/.project in the workspace (-data) and rewrites the files like the IDE: projectStorage in the
    # .cproject of CMSIS, useByScannerDiscovery in the one of sblib (SB_TEST_IDE_IMPORT_FAIL: exits with 1 after it).
    # -cleanBuild <project>/<config> writes <config>/<project>.axf into the project (SB_TEST_IDE_ERRORS: 2 errors;
    # SB_TEST_IDE_BUILD_FAILED: also "Build Failed", exit code 0; SB_TEST_IDE_CHANGES: changes the .project of the
    # project; SB_TEST_IDE_EXIT: this exit code instead). Like CDT it does not build referenced projects: out8-bcu1
    # fails with "cannot find -l<project>" unless CMSIS_CORE_LPC11xx and sblib were built in Release before. Whenever
    # it ends, it rewrites the .cproject of each project of the workspace, as the IDE does.
    cat > "$dir/mcuxpressoide" <<'EOF'
#!/bin/sh
log="$(dirname "$0")/calls.log"
echo "$*" >> "$log"
echo "env SWT_GTK3=${SWT_GTK3-unset} UBUNTU_MENUPROXY=${UBUNTU_MENUPROXY-unset}" >> "$log"
ws=""
status=0
while [ $# -gt 0 ]; do
    case $1 in
        -data) ws=$2; shift ;;
        -import)
            name=$(sed -n 's/.*<name>\([^<]*\)<\/name>.*/\1/p' "$2/.project" | head -n 1)
            mkdir -p "$ws/.metadata/.plugins/org.eclipse.core.resources/.projects/$name"
            echo "$2" > "$ws/.metadata/.plugins/org.eclipse.core.resources/.projects/$name/location"
            case $name in
                CMSIS_CORE_LPC11xx) echo '<storageModule moduleId="projectStorage"/>' >> "$2/.cproject" ;;
                sblib) echo '<option useByScannerDiscovery="false"/>' >> "$2/.cproject" ;;
            esac
            if [ -n "${SB_TEST_IDE_IMPORT_FAIL:-}" ]; then status=1; fi
            shift ;;
        -cleanBuild)
            project=${2%%/*}
            config=${2#*/}
            location=$(cat "$ws/.metadata/.plugins/org.eclipse.core.resources/.projects/$project/location")
            echo "Building $project/$config"
            # Like CDT, -cleanBuild does not build referenced projects: out8-bcu1 needs their Release outputs
            missing=""
            if [ "$project" = out8-bcu1 ]; then
                for lib in CMSIS_CORE_LPC11xx sblib; do
                    dir=$(cat "$ws/.metadata/.plugins/org.eclipse.core.resources/.projects/$lib/location")
                    if [ ! -f "$dir/Release/$lib.axf" ]; then missing="$missing -l$lib"; fi
                done
            fi
            if [ -n "$missing" ]; then
                echo "ld: cannot find$missing"
                echo "Build Failed. 1 errors, 0 warnings. (took 1s)"
                status=1
            elif [ -n "${SB_TEST_IDE_ERRORS:-}" ]; then
                echo "Build Finished. 2 errors, 0 warnings. (took 1s)"
                status=1
            else
                mkdir -p "$location/$config"
                printf 'image of %s\n' "$2" > "$location/$config/$project.axf"
                echo "Build Finished. 0 errors, 1 warnings. (took 1s)"
            fi
            if [ -n "${SB_TEST_IDE_BUILD_FAILED:-}" ]; then echo "Build Failed. (took 1s)"; fi
            if [ -n "${SB_TEST_IDE_CHANGES:-}" ]; then echo '<!-- changed -->' >> "$location/.project"; fi
            shift ;;
    esac
    shift
done
# Like the IDE: whenever it ends, it rewrites the .cproject of each project of the workspace
for location in "$ws"/.metadata/.plugins/org.eclipse.core.resources/.projects/*/location; do
    if [ -n "$ws" ] && [ -f "$location" ]; then
        echo '<!-- rewritten when the IDE ends -->' >> "$(cat "$location")/.cproject"
    fi
done
exit "${SB_TEST_IDE_EXIT:-$status}"
EOF
    {
        printf '#!/bin/sh\n# dummy of the MCUXpresso installer for test-setup.sh\n'
        printf 'mkdir -p "$SB_SETUP_FAKE_USR_LOCAL"\nlog="$SB_SETUP_FAKE_USR_LOCAL/installer.log"\n'
        printf 'echo "started in $(pwd)" >> "$log"\n'
        printf 'if IFS= read -r line; then echo "input: $line" >> "$log"; else echo "input: none" >> "$log"; fi\n'
        printf 'if [ -n "${SB_TEST_LICENSE_DECLINED:-}" ]; then exit 1; fi\n'
        printf 'ide="$SB_SETUP_FAKE_USR_LOCAL/mcuxpressoide-25.6.136/ide"\n'
        printf 'mkdir -p "$ide"\n'
        printf 'cp %q "$ide/mcuxpressoide"\n' "$dir/mcuxpressoide"
        printf 'chmod +x "$ide/mcuxpressoide"\n'
    } > "$file"
    printf 'MCUXPRESSO_VERSION=25.6.136\nMCUXPRESSO_LINUX_X86_64_FILE=%s\n' "${file##*/}"
    printf 'MCUXPRESSO_LINUX_X86_64_SHA256=%s\n' "$(hash_of "$file")"
    printf 'MCUXPRESSO_LINUX_X86_64_SIZE=%s\n' "$(stat -c %s -- "$file")"
}

# .project with the name <name> and an empty .cproject in <dir>
eclipse_fixture() {
    mkdir -p -- "$1"
    printf '<?xml version="1.0" encoding="UTF-8"?>\n<projectDescription>\n\t<name>%s</name>\n' "$2" > "$1/.project"
    printf '\t<projects>\n\t</projects>\n</projectDescription>\n' >> "$1/.project"
    printf '<?xml version="1.0" encoding="UTF-8" standalone="no"?>\n<cproject/>\n' > "$1/.cproject"
}

# Fixtures: a library with script/tool-pins.txt on branch work, apps without a submodule, Pico SDK and
# picotool repositories with the tag 2.2.0, an OpenOCD archive whose openocd stub writes its arguments to
# openocd-marker in the current folder, VS Code with two extensions (make_vscode_fixture), CLion and the dummy of the
# MCUXpresso installer (make_mcuxpresso_fixture)
make_fixtures() {
    local base="$WORK/fixture repos" sdk_hash picotool_hash openocd_sha top
    FIX_LIB="$base/lib"
    FIX_APPS="$base/apps"
    FIX_CMAKE="$base/cmake files"
    FIX_CMAKE_URL=$(file_url "$FIX_CMAKE")
    FIX_OPENOCD="$base/openocd files"
    FIX_VSCODE="$base/vscode files"
    FIX_CLION="$base/clion files"
    FIX_MCUX="$base/mcuxpresso files"
    export SB_SETUP_FAKE_PICO_SDK_GIT_URL="$base/pico-sdk"
    export SB_SETUP_FAKE_PICOTOOL_GIT_URL="$base/picotool"
    SB_SETUP_FAKE_OPENOCD_BASE_URL=$(file_url "$FIX_OPENOCD")
    export SB_SETUP_FAKE_OPENOCD_BASE_URL
    SB_SETUP_FAKE_VSCODE_BASE_URL=$(file_url "$FIX_VSCODE")
    SB_SETUP_FAKE_VSCODE_EXT_BASE_URL=$(file_url "$FIX_VSCODE/vsix")
    SB_SETUP_FAKE_CLION_BASE_URL=$(file_url "$FIX_CLION")
    export SB_SETUP_FAKE_VSCODE_BASE_URL SB_SETUP_FAKE_VSCODE_EXT_BASE_URL SB_SETUP_FAKE_CLION_BASE_URL
    if [[ -d $base ]]; then
        return
    fi
    mkdir -p -- "$FIX_LIB/script" "$FIX_LIB/openocd" "$FIX_APPS/actuators/outputs/out8-bcu1" \
        "$FIX_CMAKE/cmake-9.9.9-linux-x86_64/bin"
    printf '#!/bin/sh\nif [ "$1" = --version ]; then echo "cmake version 9.9.9"; else exec "%s/cmake" "$@"; fi\n' \
        "$STUBS" > "$FIX_CMAKE/cmake-9.9.9-linux-x86_64/bin/cmake"
    chmod +x "$FIX_CMAKE/cmake-9.9.9-linux-x86_64/bin/cmake"
    tar -czf "$FIX_CMAKE/cmake-9.9.9-linux-x86_64.tar.gz" -C "$FIX_CMAKE" cmake-9.9.9-linux-x86_64
    FIX_CMAKE_SHA=$(sha256sum -- "$FIX_CMAKE/cmake-9.9.9-linux-x86_64.tar.gz")
    FIX_CMAKE_SHA=${FIX_CMAKE_SHA%% *}
    sdk_hash=$(make_tagged_repo "$base/pico-sdk")
    picotool_hash=$(make_tagged_repo "$base/picotool")
    top="$FIX_OPENOCD/xpack-openocd-0.12.0-7"
    mkdir -p -- "$top/bin" "$top/openocd/scripts/target" "$top/openocd/scripts/interface"
    printf '#!/bin/sh\nif [ "$1" = --version ]; then echo "xPack Open On-Chip Debugger 0.12.0+dev" >&2; exit 0; fi\n' \
        > "$top/bin/openocd"
    printf 'echo "$*" >> openocd-marker\n' >> "$top/bin/openocd"
    chmod +x "$top/bin/openocd"
    touch "$top/openocd/scripts/target/rp2350.cfg" "$top/openocd/scripts/target/lpc11xx.cfg" \
        "$top/openocd/scripts/interface/cmsis-dap.cfg"
    tar -czf "$FIX_OPENOCD/xpack-openocd-0.12.0-7-linux-x64.tar.gz" -C "$FIX_OPENOCD" xpack-openocd-0.12.0-7
    openocd_sha=$(sha256sum -- "$FIX_OPENOCD/xpack-openocd-0.12.0-7-linux-x64.tar.gz")
    printf '# test\n' > "$FIX_LIB/openocd/sbdap_pico2.cfg"
    printf '# test\n' > "$FIX_LIB/openocd/sbdap_lpc1115.cfg"
    # Eclipse projects of the MCUXpresso workspace; build folders are ignored as in the repositories
    eclipse_fixture "$FIX_LIB/sblib" sblib
    eclipse_fixture "$FIX_LIB/vendor/CMSIS_CORE_LPC11xx" CMSIS_CORE_LPC11xx
    eclipse_fixture "$FIX_LIB/logging" logger
    eclipse_fixture "$FIX_APPS/actuators/outputs/out8-bcu1" out8-bcu1
    printf 'Release*\n' > "$FIX_LIB/.gitignore"
    printf 'Release*\n' > "$FIX_APPS/.gitignore"
    {
        printf '# test pins\nNINJA_VERSION=1.12.1\nARM_GNU_VERSION=14.2.rel1\nCMAKE_VERSION=9.9.9\n'
        printf 'NINJA_BASE_URL=https://example.invalid/v1.12.1\nNINJA_LINUX_X86_64_FILE=ninja-linux.zip\n'
        printf 'NINJA_LINUX_X86_64_SHA256=%s\n' "$(printf '1%.0s' {1..64})"
        printf 'CMAKE_BASE_URL=https://example.invalid/v9.9.9\n'
        printf 'CMAKE_LINUX_X86_64_FILE=cmake-9.9.9-linux-x86_64.tar.gz\n'
        printf 'CMAKE_LINUX_X86_64_SHA256=%s\n' "$FIX_CMAKE_SHA"
        printf 'PICO_SDK_VERSION=2.2.0\nPICO_SDK_COMMIT=%s\n' "$sdk_hash"
        printf 'PICO_SDK_GIT_URL=https://example.invalid/pico-sdk.git\n'
        printf 'PICOTOOL_VERSION=2.2.0\nPICOTOOL_COMMIT=%s\n' "$picotool_hash"
        printf 'PICOTOOL_GIT_URL=https://example.invalid/picotool.git\n'
        printf 'OPENOCD_VERSION=0.12.0-7\nOPENOCD_BASE_URL=https://example.invalid/v0.12.0-7\n'
        printf 'OPENOCD_LINUX_X86_64_FILE=xpack-openocd-0.12.0-7-linux-x64.tar.gz\n'
        printf 'OPENOCD_LINUX_X86_64_SHA256=%s\n' "${openocd_sha%% *}"
        make_vscode_fixture "$FIX_VSCODE"
        mkdir -p -- "$FIX_CLION"
        make_clion_fixture "$FIX_CLION"
        make_mcuxpresso_fixture "$FIX_MCUX"
    } > "$FIX_LIB/script/tool-pins.txt"
    "${GIT[@]}" -C "$FIX_LIB" init -q
    "${GIT[@]}" -C "$FIX_LIB" add -A
    "${GIT[@]}" -C "$FIX_LIB" commit -q -m lib
    "${GIT[@]}" -C "$FIX_LIB" branch -q work
    printf '{}\n' > "$FIX_APPS/actuators/outputs/out8-bcu1/CMakePresets.json"
    "${GIT[@]}" -C "$FIX_APPS" init -q
    "${GIT[@]}" -C "$FIX_APPS" add -A
    "${GIT[@]}" -C "$FIX_APPS" commit -q -m apps
    "${GIT[@]}" -C "$FIX_APPS" branch -q work
}

CUSTOM=()
custom_args() {
    make_fixtures
    CUSTOM=(--profile custom --lib-url "$FIX_LIB" --lib-branch work --apps-url "$FIX_APPS" --apps-branch work)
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

start "lib url only with custom"
run --yes --dry-run --profile forks --lib-url /x
expect 2 "--lib-url is only used with --profile custom"

start "custom needs all urls with yes"
run --yes --dry-run --profile custom --lib-url /x
expect 2 "the profile custom needs --lib-branch"

start "lib url implies custom"
custom_args
run --yes --dry-run --lib-url "$FIX_LIB" --lib-branch work --apps-url "$FIX_APPS" --apps-branch work
expect 0 "profile custom"

start "default profile forks"
run --yes --dry-run
expect 0 "https://github.com/Doumanix/software-arm-lib.git (RP235x-compatibility)"

start "profile selfbus warns"
run --yes --dry-run --profile selfbus
expect 0 "may not contain script/build-lpc.cmake"

start "profile darthyson branches"
run --yes --dry-run --profile darthyson
expect 0 "software-arm-incubation.git (dev/apps-lib-refactor)"

start "profile darthyson warns about the submodule layout"
run --yes --dry-run --profile darthyson
expect 0 "the apps of the profile darthyson still use the submodule layout"

start "profile menu names the submodule layout"
run_input 'forks\n' --dry-run
expect 0 "selfbus    Selfbus upstream main (submodule layout: IDE and CMake miss the library, to look at only)"

start "interactive profile choice"
run_input 'selfbus\n' --dry-run
expect 0 "https://github.com/selfbus/software-arm-lib.git (main)"

start "interactive enter takes forks"
run_input '\n' --dry-run
expect 0 "profile forks"

# IDE choice
start "yes takes vscode as ide"
run --yes --dry-run
if [[ $RC == 0 ]] && grep -qF "IDE (none vscode clion mcuxpresso) -> vscode (--yes)" "$DIR/setup.log"; then
    pass
else
    fail "rc $RC"
fi

start "interactive ide choice"
run_input '\nclion\n' --dry-run
if [[ $RC == 0 ]] && grep -qF "IDE (none vscode clion mcuxpresso) [vscode]:" "$OUT" &&
   grep -qF "IDE (none vscode clion mcuxpresso) -> clion" "$DIR/setup.log"; then
    pass
else
    fail "rc $RC"
fi

start "ide none in a dry run"
run --yes --dry-run --ide none
expect 0 "[5] IDE: none (--ide none)"

# MCUXpresso needs the developer (NXP account, sudo, license): never with --yes, also not from an earlier run
start "mcuxpresso with yes stops"
run --yes --dry-run --ide mcuxpresso
if [[ $RC == 2 && ! -e $DIR/setup-state.txt ]] &&
   grep -qF "ERROR: --ide mcuxpresso does not work with --yes: the download needs your NXP account" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "yes stops when the earlier run chose mcuxpresso"
printf 'option.ide=mcuxpresso\ndone=0\n' > "$DIR/setup-state.txt"
run --yes --stop-after 1
expect 2 "--ide mcuxpresso does not work with --yes"

start "interactive mcuxpresso in a dry run"
run_input '\nmcuxpresso\n' --dry-run
if [[ $RC == 0 ]] && grep -qF "IDE (none vscode clion mcuxpresso) -> mcuxpresso" "$DIR/setup.log" &&
   grep -qF "[5] free space in /usr/local: 50 GB, 4 GB needed for the MCUXpresso IDE" "$OUT" &&
   ! grep -qF "not supported by NXP" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# In an empty folder the library with the pins is not cloned yet: the plan says where file, size and SHA-256 come from
start "mcuxpresso dry run in an empty folder names the pins"
run --dry-run --ide mcuxpresso
if [[ $RC == 0 && "$(files_in_dir)" == "setup.log " ]] &&
   grep -qF "[5] plan: MCUXpresso IDE: file name, size and SHA-256 come from script/tool-pins.txt of the library," \
       "$OUT" &&
   grep -qF "which is cloned in step 3 (not yet); then wait for the download in downloads/" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "mcuxpresso on ubuntu without the nxp warning"
run --stop-after 0 --ide mcuxpresso
if [[ $RC == 0 ]] && grep -qF "[0] free space: 50 GB, 6 GB needed with MCUXpresso" "$OUT" &&
   grep -qF "[0] free space in /usr/local: 50 GB, 4 GB needed for the MCUXpresso IDE" "$OUT" &&
   ! grep -qF "not supported by NXP" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# Debian 12: NXP does not support the IDE there, only a yes continues
start "mcuxpresso on debian without an answer stops"
SB_SETUP_OS_RELEASE=$(os_release debian) run --dry-run --ide mcuxpresso
if [[ $RC == 2 ]] && grep -qF "the MCUXpresso IDE is not supported by NXP on Debian GNU/Linux 12 (bookworm)" "$OUT" &&
   grep -qF "no answer, taken as no" "$OUT" && grep -qF "ERROR: stopped: the MCUXpresso IDE is not supported" "$OUT"
then
    pass
else
    fail "rc $RC"
fi

start "mcuxpresso on debian with no stops"
SB_SETUP_OS_RELEASE=$(os_release debian) run_input '\n' --stop-after 0 --ide mcuxpresso
expect 2 "stopped: the MCUXpresso IDE is not supported by NXP on Debian"

start "mcuxpresso on debian after yes"
SB_SETUP_OS_RELEASE=$(os_release debian) run_input 'y\n' --stop-after 0 --ide mcuxpresso
if [[ $RC == 0 ]] && grep -qF "Continue with the MCUXpresso IDE on Debian GNU/Linux 12 (bookworm)? (y/N) -> y" \
       "$DIR/setup.log"; then
    pass
else
    fail "rc $RC"
fi

start "mcuxpresso chosen in step 5 on debian asks"
SB_SETUP_OS_RELEASE=$(os_release debian) run_input '\nmcuxpresso\n' --dry-run
if [[ $RC == 2 ]] && grep -qF "[5] WARNING: the MCUXpresso IDE is not supported by NXP" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# Ubuntu 26.04 is supported by the setup, but not by NXP: the same question as on Debian
start "mcuxpresso on ubuntu 26.04 without an answer stops"
SB_SETUP_OS_RELEASE=$(os_release ubuntu26) run --stop-after 0 --ide mcuxpresso
if [[ $RC == 2 ]] && grep -qF "[0] Ubuntu 26.04.1 LTS: supported" "$OUT" &&
   grep -qF "the MCUXpresso IDE is not supported by NXP on Ubuntu 26.04.1 LTS (only Ubuntu 22.04" "$OUT" &&
   grep -qF "no answer, taken as no" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "mcuxpresso on ubuntu 26.04 after yes"
SB_SETUP_OS_RELEASE=$(os_release ubuntu26) run_input 'y\n' --stop-after 0 --ide mcuxpresso
if [[ $RC == 0 ]] && grep -qF "Continue with the MCUXpresso IDE on Ubuntu 26.04.1 LTS? (y/N) -> y" \
       "$DIR/setup.log"; then
    pass
else
    fail "rc $RC"
fi

# /usr/local, where NXP installs the IDE, is checked in step 0; a dry run only warns
start "too little space in usr local"
SB_SETUP_FAKE_USR_LOCAL_FREE_KB=$((4 * 1024 * 1024 - 1)) run --stop-after 0 --ide mcuxpresso
expect 2 "ERROR: only 3 GB free in /usr/local, the MCUXpresso IDE needs 4 GB there"

start "too little space in usr local in a dry run"
SB_SETUP_FAKE_USR_LOCAL_FREE_KB=1000 run --dry-run --stop-after 0 --ide mcuxpresso
expect 0 "WARNING: only 0 GB free in /usr/local, the MCUXpresso IDE needs 4 GB there; the setup would stop here"

start "usr local that does not exist yet"
SB_SETUP_FAKE_USR_LOCAL="$DIR/no such/local" SB_SETUP_FAKE_USR_LOCAL_FREE_KB="" run --stop-after 0 --ide mcuxpresso
expect 0 "[0] free space in $DIR/no such/local: "

start "unknown ide"
run --yes --dry-run --ide eclipse
expect 2 "unknown IDE 'eclipse', choose one of: none vscode clion mcuxpresso"

start "stop-after needs a step"
run --yes --dry-run --stop-after 9
expect 2 "--stop-after needs a step"

# os-release and architecture
start "ubuntu 24.04 supported"
run --yes --dry-run
expect 0 "Ubuntu 24.04.1 LTS: supported"

start "ubuntu 26.04 supported"
SB_SETUP_OS_RELEASE=$(os_release ubuntu26) run --yes --dry-run
expect 0 "Ubuntu 26.04.1 LTS: supported"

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
SB_SETUP_FAKE_FREE_KB=1000 run --yes --stop-after 0
expect 2 "GB are needed"

# A dry run writes only setup.log: too little space is a warning there
start "too little space in a dry run"
SB_SETUP_FAKE_FREE_KB=1000 run --yes --dry-run --ide none
if [[ $RC == 0 && "$(files_in_dir)" == "setup.log " ]] &&
   grep -qF "WARNING: only 0 GB free in $DIR, 4 GB are needed (about 2.5 GB); the setup would stop here" "$OUT" &&
   grep -qF "dry run finished" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# Minimum and warning by IDE (GB): none 4 and 10, vscode 6 and 12, clion 12 and 18, mcuxpresso 6 and 12 (without
# --yes, which it refuses); --yes without --ide is vscode.
# With enough space step 0 names the minimum of the IDE
while read -r ide min warning with; do
    start "space limits with ide $ide are $min and $warning GB"
    args=(--stop-after 0)
    if [[ $ide != mcuxpresso ]]; then
        args+=(--yes)
    fi
    if [[ $ide != default ]]; then
        args+=(--ide "$ide")
    fi
    SB_SETUP_FAKE_FREE_KB=$((min * 1024 * 1024 - 1)) run "${args[@]}"
    rc_min=$RC
    below_min=$(grep -cF "only $((min - 1)) GB free in $DIR, $min GB are needed" "$OUT") || true
    rm -f -- "$DIR/setup-state.txt"
    SB_SETUP_FAKE_FREE_KB=$((min * 1024 * 1024)) run "${args[@]}"
    rc_warn=$RC
    warned=$(grep -cF "WARNING: less than $warning GB free: enough for this setup" "$OUT") || true
    rm -f -- "$DIR/setup-state.txt"
    SB_SETUP_FAKE_FREE_KB=$((warning * 1024 * 1024)) run "${args[@]}"
    if [[ $rc_min == 2 && $below_min == 1 && $rc_warn == 0 && $warned == 1 && $RC == 0 ]] &&
       grep -qF "[0] free space: $warning GB, $min GB needed $with" "$OUT" && ! grep -qF "less than" "$OUT"; then
        pass
    else
        fail "rc $rc_min below $min GB, $rc_warn at $min GB, $RC at $warning GB"
    fi
done <<'EOF'
none 4 10 without an IDE
vscode 6 12 with VS Code
default 6 12 with VS Code
clion 12 18 with CLion
mcuxpresso 6 12 with MCUXpresso
EOF

# Step 0 counts the default vscode; CLion chosen in step 5 is checked again before its download
start "clion chosen in step 5 checks the space again"
custom_args
SB_SETUP_FAKE_FREE_KB=$((8 * 1024 * 1024)) SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" \
    run_input 'clion\n' --stop-after 5 "${CUSTOM[@]}"
if [[ $RC == 2 && ! -e $DIR/tools/clion-9.9.9 && ! -e $DIR/downloads/CLion-9.9.9.tar.gz ]] &&
   grep -qF "[0] free space: 8 GB, 6 GB needed with VS Code" "$OUT" &&
   grep -qF "[5] ERROR: only 8 GB free in $DIR, 12 GB are needed" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "no network with forks"
SB_SETUP_FAKE_NET=fail run --yes --dry-run
expect 2 "github.com is not reachable"

start "no network with local custom"
custom_args
SB_SETUP_FAKE_NET=fail run --yes --dry-run "${CUSTOM[@]}"
expect 0 "do not need it"

start "no network with file urls"
SB_SETUP_FAKE_NET=fail run --yes --dry-run --profile custom --lib-url file:///x/lib --lib-branch work \
    --apps-url file:///x/apps --apps-branch work
expect 0 "do not need it"

start "no network with one remote url"
SB_SETUP_FAKE_NET=fail run --yes --dry-run --profile custom --lib-url file:///x/lib --lib-branch work \
    --apps-url https://example.invalid/apps.git --apps-branch work
expect 2 "github.com is not reachable"

# CMake version
CASE="version_ge"
OUT=""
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
   grep -qF "sudo apt-get install -y ca-certificates" "$OUT" && grep -qF "? (Y/n) -> (no answer)" "$DIR/setup.log" &&
   ! grep -qF "(Y/n) -> y" "$DIR/setup.log"; then
    pass
else
    fail "exit code $RC or sudo was called"
fi

start "sudo after yes"
make_sudo_stubs
PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_INSTALLED_PKGS="git curl" run_input 'y\n' --profile forks --stop-after 2
if [[ $RC == 0 ]] && grep -qF "install -y -- ca-certificates" "$DIR/sudo-marker" &&
   grep -qF "? (Y/n) -> y" "$DIR/setup.log"; then
    pass
else
    fail "exit code $RC or sudo not called"
fi

# --yes alone takes the recommended answers but never runs sudo; the udev rule: see "udev with yes without allow-sudo"
start "packages with yes without allow-sudo"
make_sudo_stubs
PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_INSTALLED_PKGS="git curl" run --yes --profile forks --stop-after 2
if [[ $RC == 3 && ! -e $DIR/sudo-marker ]] && grep -qF "sudo apt-get install -y ca-certificates" "$OUT"; then
    pass
else
    fail "exit code $RC or sudo was called"
fi

# A package source that is not reachable: apt-get update fails, the install is tried anyway. The stub sudo runs the
# stub apt-get, its install ends with SB_TEST_APT_INSTALL_RC.
for install_rc in 0 100; do
    start "apt-get update fails, install ends with $install_rc"
    make_sudo_stubs
    printf '#!/bin/sh\necho "sudo $*" >> "%s/sudo-marker"\nexec "$@"\n' "$DIR" > "$DIR/stub bin/sudo"
    cat > "$DIR/stub bin/apt-get" <<'EOF'
#!/bin/sh
case $1 in
    update) echo "E: The repository 'file:/cdrom noble Release' no longer has a Release file."; exit 100 ;;
    install) exit "$SB_TEST_APT_INSTALL_RC" ;;
esac
EOF
    SB_TEST_APT_INSTALL_RC=$install_rc PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_INSTALLED_PKGS="git curl" \
        run --yes --allow-sudo --profile forks --stop-after 2
    hint="a package source is not reachable, see setup.log and /etc/apt/sources.list*"
    if grep -qF "WARNING: sudo apt-get update failed; $hint; trying the install anyway" "$OUT" &&
       grep -qF "sudo apt-get install -y -- ca-certificates" "$DIR/sudo-marker" &&
       grep -qF "no longer has a Release file" "$DIR/setup.log" &&
       if [[ $install_rc == 0 ]]; then
           [[ $RC == 0 ]] && ! grep -qF "ERROR" "$OUT"
       else
           [[ $RC == 3 ]] && grep -qF "ERROR: sudo apt-get install failed; $hint" "$OUT"
       fi; then
        pass
    else
        fail "exit code $RC"
    fi
done

start "untested distribution without an answer"
SB_SETUP_OS_RELEASE=$(os_release fedora) run --dry-run
expect 2 "no answer, taken as no"

start "host tests need build-essential"
SB_SETUP_FAKE_INSTALLED_PKGS="git curl ca-certificates xz-utils unzip tar coreutils" \
    run --yes --dry-run --with-host-tests
expect 0 "missing packages: build-essential"

# dry run
start "dry run writes only the log"
custom_args
run --yes --dry-run "${CUSTOM[@]}"
if [[ $RC == 0 && "$(files_in_dir)" == "setup.log " ]]; then pass; else fail "rc $RC, files: $(files_in_dir)"; fi

# Repositories, state and resume
start "clone until step 3"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
if [[ $RC == 0 && -f $lib/script/tool-pins.txt ]] &&
   [[ "$(git -C "$lib" symbolic-ref --short HEAD)" == work ]] &&
   [[ ! -e $DIR/repos/software-arm-incubation/software-arm-lib ]] &&
   [[ -z "$(git -C "$DIR/repos/software-arm-incubation" config --get-regexp '^submodule\.' || true)" ]] &&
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
run --yes --stop-after 4 --profile custom --lib-url "$FIX_LIB" --lib-branch other --apps-url "$FIX_APPS" \
    --apps-branch work
expect 2 "the earlier run used 'work'. Use --restart"

# Earlier layout: the library in the submodule path of the apps and none next to them. The setup stops before any step
# with the way to move it and changes nothing (also not with --restart).
start "old layout stops with a hint"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
old="$DIR/repos/software-arm-incubation/software-arm-lib"
# Without a clone next to the apps (a broken setup) the checks below fail, the suite goes on
mv -- "$DIR/repos/software-arm-lib" "$old" || true
state_before=$(cat "$DIR/setup-state.txt")
run --yes --stop-after 4 --restart
if [[ $RC == 4 && -d $old/.git && ! -e $DIR/repos/software-arm-lib ]] &&
   grep -qF "ERROR: the library is in $old, the submodule path of the earlier layout." "$OUT" &&
   grep -qF "Move it (mv \"$old\" \"$DIR/repos/software-arm-lib\") and run the setup again with --restart" "$OUT" &&
   [[ "$(cat "$DIR/setup-state.txt")" == "$state_before" && ! -e $DIR/setup-state.txt.old ]] &&
   ! grep -qF "[0] " "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# Both layouts: the clone next to the apps is used, the old one only gets a warning and stays
start "old layout clone besides the new one warns"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
old="$DIR/repos/software-arm-incubation/software-arm-lib"
"${GIT[@]}" clone -q -- "$FIX_LIB" "$old" || true
run --yes --stop-after 4
if [[ $RC == 0 && -d $old/.git ]] &&
   grep -qF "WARNING: $old is a library clone of the earlier layout and is not used; the library is" "$OUT" &&
   grep -qx 'done=4' "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

# The profile custom was called eigen in earlier versions; such a state continues, also with --profile custom
start "resume takes the old profile name eigen as custom"
custom_args
{
    printf 'option.profile=eigen\noption.lib_url=%s\noption.lib_branch=work\n' "$FIX_LIB"
    printf 'option.apps_url=%s\noption.apps_branch=work\ndone=0\ndone=1\n' "$FIX_APPS"
} > "$DIR/setup-state.txt"
run --yes --stop-after 2 "${CUSTOM[@]}"
if [[ $RC == 0 ]] && grep -qF "the earlier run used the profile eigen, now called custom" "$OUT" &&
   grep -qx 'option.profile=custom' "$DIR/setup-state.txt" && grep -qx 'done=2' "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

# The earlier run stopped before step 5, so it has no IDE yet
start "resume takes an ide given now"
DIR="$CLONED"
OUT="$DIR.ide.out"
run --yes --stop-after 4 --ide clion
if [[ $RC == 0 ]] && grep -qx 'option.ide=' "$DIR/setup-state.txt" && grep -qF "[4] done in an earlier run" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "restart keeps repos"
DIR="$CLONED"
OUT="$DIR.restart.out"
run --yes --restart --stop-after 3 "${CUSTOM[@]}"
if [[ $RC == 0 && -f $DIR/setup-state.txt.old ]] && grep -qF "[3] lib: existing clone kept" "$OUT" &&
   grep -qF "[3] apps: existing clone kept" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "existing clone with wrong remote"
custom_args
mkdir -p -- "$DIR/repos"
git clone -q -- "$FIX_LIB" "$DIR/repos/software-arm-incubation"
before=$(git -C "$DIR/repos/software-arm-incubation" rev-parse HEAD)
run --yes --stop-after 3 "${CUSTOM[@]}"
if [[ $RC == 4 ]] && grep -qF "Nothing changed" "$OUT" &&
   [[ "$(git -C "$DIR/repos/software-arm-incubation" rev-parse HEAD)" == "$before" ]] &&
   [[ "$(git -C "$DIR/repos/software-arm-incubation" status --porcelain)" == "" ]]; then
    pass
else
    fail "rc $RC"
fi

start "not empty folder is kept"
custom_args
mkdir -p -- "$DIR/repos/software-arm-incubation"
printf 'mine\n' > "$DIR/repos/software-arm-incubation/file.txt"
run --yes --stop-after 3 "${CUSTOM[@]}"
expect 4 "exists and is not empty"

start "dry run on existing clone"
DIR="$CLONED"
OUT="$DIR.dry.out"
run --yes --dry-run --restart "${CUSTOM[@]}"
expect 0 "[3] lib: existing clone kept"

# CMake download (file://) and pins
start "cmake download with hash"
custom_args
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 SB_SETUP_FAKE_CMAKE_BASE_URL="$FIX_CMAKE_URL" \
    run --yes --stop-after 4 "${CUSTOM[@]}"
if [[ $RC == 0 && -x $DIR/tools/cmake-9.9.9/bin/cmake && -f $DIR/downloads/cmake-9.9.9-linux-x86_64.tar.gz ]] &&
   grep -qF "tool.cmake=$DIR/tools/cmake-9.9.9/bin/cmake" "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

start "cmake download wrong hash"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
zeros=0000000000000000000000000000000000000000000000000000000000000000
sed -i "s/^CMAKE_LINUX_X86_64_SHA256=.*/CMAKE_LINUX_X86_64_SHA256=$zeros/" "$lib/script/tool-pins.txt"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 SB_SETUP_FAKE_CMAKE_BASE_URL="$FIX_CMAKE_URL" run --yes --stop-after 4
if [[ $RC == 2 && ! -e $DIR/tools/cmake-9.9.9 && ! -e $DIR/downloads/cmake-9.9.9-linux-x86_64.tar.gz ]] &&
   grep -qF "Nothing extracted" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# A file in downloads/ whose hash does not match the pin is not used: it is downloaded again
start "changed file in downloads is downloaded again"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
mkdir -p -- "$DIR/downloads"
printf 'changed\n' > "$DIR/downloads/cmake-9.9.9-linux-x86_64.tar.gz"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 SB_SETUP_FAKE_CMAKE_BASE_URL="$FIX_CMAKE_URL" run --yes --stop-after 4
if [[ $RC == 0 && -x $DIR/tools/cmake-9.9.9/bin/cmake ]] &&
   [[ "$(hash_of "$DIR/downloads/cmake-9.9.9-linux-x86_64.tar.gz")" == \
      "$(hash_of "$FIX_CMAKE/cmake-9.9.9-linux-x86_64.tar.gz")" ]] &&
   grep -qF "downloading $FIX_CMAKE_URL/cmake-9.9.9-linux-x86_64.tar.gz" "$OUT" &&
   ! grep -qF "already downloaded" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# An archive with the pinned hash but without bin/cmake in its top folder is not taken
start "cmake archive without bin/cmake"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
mkdir -p -- "$DIR/bad cmake/cmake-9.9.9-linux-x86_64/bin"
printf '#!/bin/sh\n' > "$DIR/bad cmake/cmake-9.9.9-linux-x86_64/bin/ctest"
chmod +x "$DIR/bad cmake/cmake-9.9.9-linux-x86_64/bin/ctest"
tar -czf "$DIR/bad cmake/cmake-9.9.9-linux-x86_64.tar.gz" -C "$DIR/bad cmake" cmake-9.9.9-linux-x86_64
sed -i "s/^CMAKE_LINUX_X86_64_SHA256=.*/CMAKE_LINUX_X86_64_SHA256=$(hash_of \
    "$DIR/bad cmake/cmake-9.9.9-linux-x86_64.tar.gz")/" "$lib/script/tool-pins.txt"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 SB_SETUP_FAKE_CMAKE_BASE_URL=$(file_url "$DIR/bad cmake") run --yes --stop-after 4
if [[ $RC == 2 && ! -e $DIR/tools/cmake-9.9.9 ]] &&
   grep -qF "cmake-9.9.9-linux-x86_64.tar.gz does not contain exactly one */bin/cmake" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "pins with a square bracket"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
printf 'OTHER_VALUE=a[b\n' >> "$lib/script/tool-pins.txt"
run --yes --stop-after 4
if [[ $RC == 2 && ! -e $DIR/tools/pico-sdk-2.2.0 ]] &&
   grep -qF "tool-pins.txt:$(wc -l < "$lib/script/tool-pins.txt"): unsupported character" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "pins cmake url not https"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
sed -i 's|^CMAKE_BASE_URL=https://|CMAKE_BASE_URL=http://|' "$lib/script/tool-pins.txt"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 run --yes --stop-after 4
if [[ $RC == 2 && ! -e $DIR/downloads ]] && grep -qF "CMAKE_BASE_URL must start with https://" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "pins cmake hash not hex"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
sed -i 's/^CMAKE_LINUX_X86_64_SHA256=.*/CMAKE_LINUX_X86_64_SHA256=ABC/' "$lib/script/tool-pins.txt"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 run --yes --stop-after 4
if [[ $RC == 2 && ! -e $DIR/downloads ]] && grep -qF "is not a SHA-256" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "pins duplicate key"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
printf 'CMAKE_VERSION=1\n' >> "$DIR/repos/software-arm-lib/script/tool-pins.txt"
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 run --yes --stop-after 4
expect 2 "duplicate key CMAKE_VERSION"

# The IDE pins of this repository pass the checks of the script, which include the rule that each dependency in
# VSCODE_EXT_<name>_DEPENDS comes before <name>; the rule is not empty: some listed extension has dependencies
CASE="repository pins of vs code, its extensions and clion"
RC=0
OUT=""
ide_pins=$(
    # shellcheck source=../selfbus-setup.sh
    source "$SETUP"
    SB_LOG=/dev/null
    read_pins "$(dirname -- "$SETUP")/../tool-pins.txt"
    check_vscode_pins tool-pins.txt
    check_download_pins tool-pins.txt CLION ide
    for name in "${SB_VSCODE_EXTENSIONS[@]}"; do
        if [[ -n ${SB_PIN[VSCODE_EXT_${name}_DEPENDS]:-} ]]; then
            printf '%s ' "$name"
        fi
    done
) || RC=$?
if [[ $RC == 0 && -n $ide_pins ]]; then pass; else fail "rc $RC, extensions with dependencies: '$ide_pins'"; fi

# Each case: a pin changed with sed, the error expected from the checks; @<key>@ in both is the value of <key> in
# tool-pins.txt. "reversed" installs the extensions in the reverse order, a dependency then comes after its user.
while IFS='|' read -r what change error; do
    CASE="ide pins: $what"
    RC=0
    OUT="$WORK/ide-pins.out"
    while [[ "$change|$error" =~ @([A-Z0-9_]+)@ ]]; do
        value=$(sed -n "s/^${BASH_REMATCH[1]}=//p" "$(dirname -- "$SETUP")/../tool-pins.txt")
        change=${change//"${BASH_REMATCH[0]}"/"$value"}
        error=${error//"${BASH_REMATCH[0]}"/"$value"}
    done
    if [[ $change == reversed ]]; then
        awk '/^VSCODE_EXTENSIONS=/ { sub(/^VSCODE_EXTENSIONS=/, ""); line = ""
                                     for (i = NF; i > 0; i--) line = line " " $i
                                     $0 = "VSCODE_EXTENSIONS=" substr(line, 2) } { print }' \
            "$(dirname -- "$SETUP")/../tool-pins.txt" > "$WORK/ide pins.txt"
    else
        sed "$change" "$(dirname -- "$SETUP")/../tool-pins.txt" > "$WORK/ide pins.txt"
    fi
    (
        # shellcheck source=../selfbus-setup.sh
        source "$SETUP"
        SB_LOG=/dev/null
        read_pins "$WORK/ide pins.txt"
        check_vscode_pins "$WORK/ide pins.txt"
        check_download_pins "$WORK/ide pins.txt" CLION ide
    ) > "$OUT" 2>&1 || RC=$?
    expect 2 "$error"
done <<'EOF'
vs code url without commit|/^VSCODE_BASE_URL=/s#/@VSCODE_COMMIT@##|neither VSCODE_BASE_URL
vs code commit not a hash|s#^VSCODE_COMMIT=.*#VSCODE_COMMIT=@VSCODE_VERSION@#|VSCODE_COMMIT is not a commit hash
vs code hash not hex|s#^VSCODE_LINUX_X86_64_SHA256=.*#VSCODE_LINUX_X86_64_SHA256=abc#|is not a SHA-256
clion url not https|s#^CLION_BASE_URL=https:#CLION_BASE_URL=http:#|CLION_BASE_URL must start with https://
clion file without version|/^CLION_LINUX_X86_64_FILE=/s#-@CLION_VERSION@##|nor CLION_LINUX_X86_64_FILE
extension name|s#^VSCODE_EXTENSIONS=#VSCODE_EXTENSIONS=cmake-tools #|'cmake-tools' is not a name of A-Z
extension without a pin|s#^VSCODE_EXTENSIONS=#VSCODE_EXTENSIONS=OTHER #|missing value for VSCODE_EXT_OTHER_VERSION
extension id|s#^VSCODE_EXT_CPPTOOLS_ID=.*#VSCODE_EXT_CPPTOOLS_ID=cpptools#|VSCODE_EXT_CPPTOOLS_ID is not an extension ID
extension url no version|/^VSCODE_EXT_CPPTOOLS_BASE_URL=/s#@VSCODE_EXT_CPPTOOLS_VERSION@##|does not contain the version
dependency not listed|s#^VSCODE_EXT_CPPTOOLS_ID=#VSCODE_EXT_CPPTOOLS_DEPENDS=OTHER\n&#|OTHER must come before CPPTOOLS
extensions in reverse order|reversed|must come before
EOF

# The MCUXpresso pins of this repository: file, SHA-256 and size of an own download, no base URL (NXP account)
CASE="repository pins of mcuxpresso"
RC=0
OUT="$WORK/mcuxpresso-pins.out"
(
    # shellcheck source=../selfbus-setup.sh
    source "$SETUP"
    SB_LOG=/dev/null
    read_pins "$(dirname -- "$SETUP")/../tool-pins.txt"
    check_mcuxpresso_pins tool-pins.txt
    printf 'pins %s|%s|%s|%s|%s\n' "${SB_PIN[MCUXPRESSO_VERSION]}" "${SB_PIN[MCUXPRESSO_LINUX_X86_64_FILE]}" \
        "${SB_PIN[MCUXPRESSO_LINUX_X86_64_SHA256]}" "${SB_PIN[MCUXPRESSO_LINUX_X86_64_SIZE]}" \
        "${SB_PIN[MCUXPRESSO_BASE_URL]-no base url}"
) > "$OUT" 2>&1 || RC=$?
expect 0 "pins 25.6.136|mcuxpressoide-25.6.136.x86_64.deb.bin|$(printf '%s' \
    0f51cb9e29d85aadcf9e10c1721f9b3886095a1cec9c98e1d0d74b063578596a)|1388685759|no base url"

while IFS='|' read -r what change error; do
    CASE="mcuxpresso pins: $what"
    RC=0
    OUT="$WORK/mcuxpresso-pins.out"
    sed "$change" "$(dirname -- "$SETUP")/../tool-pins.txt" > "$WORK/mcuxpresso pins.txt"
    (
        # shellcheck source=../selfbus-setup.sh
        source "$SETUP"
        SB_LOG=/dev/null
        read_pins "$WORK/mcuxpresso pins.txt"
        check_mcuxpresso_pins "$WORK/mcuxpresso pins.txt"
    ) > "$OUT" 2>&1 || RC=$?
    expect 2 "$error"
done <<'EOF'
size missing|/^MCUXPRESSO_LINUX_X86_64_SIZE=/d|missing value for MCUXPRESSO_LINUX_X86_64_SIZE
size not a number|s#^MCUXPRESSO_LINUX_X86_64_SIZE=.*#MCUXPRESSO_LINUX_X86_64_SIZE=1.3G#|SIZE is not a size in bytes
hash not hex|s#^MCUXPRESSO_LINUX_X86_64_SHA256=.*#MCUXPRESSO_LINUX_X86_64_SHA256=ABC#|SHA256 is not a SHA-256
file without version|s#^\(MCUXPRESSO_LINUX_X86_64_FILE=\).*#\1ide.deb.bin#|is not a file name with
file with a path|s#^MCUXPRESSO_LINUX_X86_64_FILE=#&../#|is not a file name with the version
version not numeric|s#^MCUXPRESSO_VERSION=.*#MCUXPRESSO_VERSION=latest#|MCUXPRESSO_VERSION is not a version
EOF

start "no download and old cmake"
custom_args
SB_SETUP_FAKE_CMAKE_VERSION=3.25.1 run --yes --stop-after 4 --no-download "${CUSTOM[@]}"
expect 2 "--no-download is set"

# Steps 0-4 with the system CMake of the hook, then a stub CMake that leaves a marker with its arguments and environment
setup_fake_cmake() {
    custom_args
    run --yes --stop-after 4 "${CUSTOM[@]}" "$@"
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
   grep -qF "7a  FAIL" "$DIR/setup-report.txt" && grep -qF "Profile: custom" "$DIR/setup-report.txt" &&
   grep -qF "tool.cmake=$DIR/fake-cmake" "$DIR/setup-state.txt" &&
   [[ -f $DIR/selfbus-env.sh ]] && bash -n "$DIR/selfbus-env.sh"; then
    pass
else
    fail "rc $RC"
fi

start "build check calls build-lpc.cmake"
setup_fake_cmake
printf '# stub\n' > "$DIR/repos/software-arm-lib/script/build-lpc.cmake"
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

# RP2350: options, Pico SDK and picotool
start "profile without rp pins names no-rp"
run --yes --dry-run --profile darthyson
if [[ $RC == 0 ]] && grep -qF "may not have the Pico SDK, picotool and OpenOCD pins" "$OUT" &&
   grep -qF -- "--no-rp and --no-debug set up the LPC11xx part only" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "no pins warning with no-rp and no-debug"
run --yes --dry-run --profile selfbus --no-rp --no-debug
if [[ $RC == 0 ]] && ! grep -qF "may not have the Pico SDK" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# The library of the profile forks has the pins of the Pico SDK, picotool, OpenOCD and the IDEs
start "profile forks warns not about the pins"
run --yes --dry-run --profile forks
if [[ $RC == 0 ]] && grep -qF "profile forks" "$OUT" && ! grep -qF "may not have the Pico SDK" "$OUT" &&
   ! grep -qF "may not have the IDE pins" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "dry run plans rp and debug"
run --yes --dry-run
if [[ $RC == 0 ]] && grep -qF "plan: clone the Pico SDK and build picotool" "$OUT" &&
   grep -qF "plan: download the OpenOCD pinned" "$OUT" && grep -qF "(d) cmake --workflow --preset build-rp2350" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "no-rp skips rp and build-essential"
SB_SETUP_FAKE_INSTALLED_PKGS="git curl ca-certificates xz-utils unzip tar coreutils" run --yes --dry-run --no-rp
if [[ $RC == 0 ]] && grep -qF "Pico SDK and picotool: skipped (--no-rp)" "$OUT" &&
   grep -qF "all packages installed" "$OUT" && ! grep -qF "plan: (d)" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "missing usb packages are optional"
run --yes --profile forks --stop-after 2
if [[ $RC == 0 ]] && grep -qF "missing optional packages: libusb-1.0-0-dev pkg-config" "$OUT" &&
   grep -qF "continuing without the optional packages" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "pico sdk until step 4b"
custom_args
run --yes --stop-after 4b "${CUSTOM[@]}"
sdk="$DIR/tools/pico-sdk-2.2.0"
pin=$(sed -n 's/^PICO_SDK_COMMIT=//p' "$FIX_LIB/script/tool-pins.txt")
if [[ $RC == 0 && "$(git -C "$sdk" rev-parse HEAD)" == "$pin" && ! -e $DIR/tools/picotool-2.2.0 ]] &&
   grep -qF "stopped after step 4b" "$OUT" && grep -qF "commit $pin checked" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "stop-after 4b with no-rp"
custom_args
run --yes --no-rp --stop-after 4b "${CUSTOM[@]}"
if [[ $RC == 0 ]] && grep -qF "stopped after step 4 (--stop-after 4b)" "$OUT" && ! grep -q '^\[[567]\]' "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "stop-after 4b when step 4 is done"
custom_args
run --yes --stop-after 4 "${CUSTOM[@]}"
run --yes --stop-after 4b
if [[ $RC == 0 ]] && grep -qF "[4] done in an earlier run" "$OUT" && ! grep -q '^\[[567]\]' "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "stop-after 4b in a dry run without pins"
custom_args
run --yes --dry-run --stop-after 4b "${CUSTOM[@]}"
if [[ $RC == 0 ]] && grep -qF "stopped after step 4 (--stop-after 4b)" "$OUT" && ! grep -q '^\[[567]\]' "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "pico sdk wrong commit"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
sed -i "s/^PICO_SDK_COMMIT=.*/PICO_SDK_COMMIT=$(printf '0%.0s' {1..40})/" "$lib/script/tool-pins.txt"
run --yes --stop-after 4b
if [[ $RC == 2 && ! -e $DIR/tools/pico-sdk-2.2.0 && ! -e $DIR/tools/.pico-sdk-2.2.0.part ]] &&
   grep -qF "expected 0000000000" "$OUT" && grep -qF "Nothing kept" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# A Pico SDK folder from elsewhere at another commit is neither used nor changed
start "pico sdk folder at another commit"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
other=$(make_tagged_repo "$DIR/tools/pico-sdk-2.2.0")
run --yes --stop-after 4b
if [[ $RC == 2 && "$(git -C "$DIR/tools/pico-sdk-2.2.0" rev-parse HEAD)" == "$other" ]] &&
   grep -qF "is at commit $other, expected $pin. Nothing changed" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "pins pico sdk commit with 39 digits"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
sed -i 's/^\(PICO_SDK_COMMIT=.\{39\}\).$/\1/' "$lib/script/tool-pins.txt"
run --yes --stop-after 4b
if [[ $RC == 2 && ! -e $DIR/tools/pico-sdk-2.2.0 ]] && grep -qF "PICO_SDK_COMMIT is not a commit hash" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# Without the test hooks curl gets only HTTPS (also after redirects) and git only https://; the calls in setup.log of
# stubs for curl and git that fail
start "downloads and clones only over https"
mkdir -p -- "$DIR/stub bin"
printf '#!/bin/sh\nexit 1\n' > "$DIR/stub bin/curl"
cp -- "$DIR/stub bin/curl" "$DIR/stub bin/git"
chmod +x "$DIR/stub bin/curl" "$DIR/stub bin/git"
RC=0
for call in download clone; do
    (
        # shellcheck source=../selfbus-setup.sh
        source "$SETUP"
        SB_LOG="$DIR/setup.log"
        SB_DOWNLOADS="$DIR/downloads"
        PATH="$DIR/stub bin:$PATH"
        if [[ $call == download ]]; then
            download_checked https://example.invalid/x.tar.gz x.tar.gz "$(printf '1%.0s' {1..64})"
        else
            clone_pinned test https://example.invalid/x.git 2.2.0 "$(printf '1%.0s' {1..40})" "$DIR/x"
        fi
    ) >> "$OUT" 2>&1 < /dev/null || RC=$((RC + $?))
done
if [[ $RC == 4 ]] &&
   grep -qF "> curl --proto =https --proto-redir =https --fail" "$DIR/setup.log" &&
   grep -qF -- "--speed-limit 10240 --speed-time 60 --connect-timeout 30 --retry 2" "$DIR/setup.log" &&
   grep -qF "> git -c protocol.allow=never -c protocol.https.allow=always clone" "$DIR/setup.log" &&
   ! grep -qF -e "protocol.file" -e "https,file" "$DIR/setup.log"; then
    pass
else
    fail "rc $RC: $(cat "$DIR/setup.log")"
fi

# A server on 127.0.0.1 takes the connection and never answers (the TLS handshake hangs): curl gives up after the
# time of the hook, tries twice more (3 attempts), and the setup stops as on every failed download, without the
# .part file an earlier run left there
HANG_TIMEOUT=2
HANG_ATTEMPTS=3
HANG_LIMIT=60
# The server gets 50 x 0.1 s to give its port; it lives longer than HANG_LIMIT, so that curl ends by its own times
HANG_START_TRIES=50
HANG_SERVER=""

stop_hanging_server() {
    kill "$HANG_SERVER" 2> /dev/null || true
    wait "$HANG_SERVER" 2> /dev/null || true
}

# Starts the server in the background, its port goes to DIR/port; false (and the server ended) if no port comes
start_hanging_server() {
    local tries=0
    python3 -c 'import socket, sys, time
server = socket.socket()
server.bind(("127.0.0.1", 0))
server.listen(8)
print(server.getsockname()[1], flush=True)
time.sleep(int(sys.argv[1]))' "$((2 * HANG_LIMIT))" > "$DIR/port" &
    HANG_SERVER=$!
    while [[ ! -s $DIR/port ]] && ((tries < HANG_START_TRIES)); do
        sleep 0.1
        tries=$((tries + 1))
    done
    if [[ -s $DIR/port ]]; then
        return 0
    fi
    stop_hanging_server
    return 1
}

start "download that hangs stops"
if ! python3 -c 'import socket' > /dev/null 2>&1; then
    skip "no python3 for the local server"
elif ! start_hanging_server; then
    fail "the local server on 127.0.0.1 gave no port within $HANG_START_TRIES tries"
else
    url="https://127.0.0.1:$(cat "$DIR/port")/x.tar.gz"
    mkdir -p -- "$DIR/downloads"
    : > "$DIR/downloads/x.tar.gz.part"
    began=$SECONDS
    RC=0
    (
        # shellcheck source=../selfbus-setup.sh
        source "$SETUP"
        SB_LOG="$DIR/setup.log"
        SB_DOWNLOADS="$DIR/downloads"
        SB_SETUP_FAKE_DOWNLOAD_TIMEOUT=$HANG_TIMEOUT download_checked "$url" x.tar.gz "$(printf '1%.0s' {1..64})"
    ) >> "$OUT" 2>&1 < /dev/null || RC=$?
    took=$((SECONDS - began))
    stop_hanging_server
    if [[ $RC == 2 ]] && grep -qF "download of $url failed (the connection may be too slow or broken)" "$OUT" &&
       grep -qF -- "--speed-limit 10240 --speed-time $HANG_TIMEOUT --connect-timeout $HANG_TIMEOUT --retry 2" \
           "$DIR/setup.log" &&
       ((took >= HANG_TIMEOUT * HANG_ATTEMPTS && took < HANG_LIMIT)) && [[ ! -e $DIR/downloads/x.tar.gz.part ]]; then
        pass
    else
        fail "rc $RC after $took s"
    fi
fi

start "pico sdk after an interrupted clone"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
mkdir -p -- "$DIR/tools/.pico-sdk-2.2.0.part"
"${GIT[@]}" -C "$DIR/tools/.pico-sdk-2.2.0.part" init -q
run --yes --stop-after 4b
if [[ $RC == 0 && "$(git -C "$DIR/tools/pico-sdk-2.2.0" rev-parse HEAD)" == "$pin" ]] &&
   [[ ! -e $DIR/tools/.pico-sdk-2.2.0.part ]]; then
    pass
else
    fail "rc $RC"
fi

start "pins pico sdk url not https"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
sed -i 's|^PICO_SDK_GIT_URL=https://|PICO_SDK_GIT_URL=http://|' "$lib/script/tool-pins.txt"
run --yes --stop-after 4b
if [[ $RC == 2 && ! -e $DIR/tools/pico-sdk-2.2.0 ]] && grep -qF "PICO_SDK_GIT_URL must start with https://" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "picotool without usb"
custom_args
run --yes --stop-after 4 "${CUSTOM[@]}"
if [[ $RC == 0 && -f $DIR/tools/picotool-2.2.0/lib/cmake/picotool/picotoolConfig.cmake ]] &&
   [[ ! -e $DIR/tools/.picotool-src && ! -e $DIR/tools/.picotool-build ]] &&
   grep -qF -- "-DPICOTOOL_NO_LIBUSB=1" "$DIR/picotool-cmake.log" &&
   grep -qF -- "-DPICO_SDK_PATH=$DIR/tools/pico-sdk-2.2.0" "$DIR/picotool-cmake.log" &&
   grep -qF "no USB: flash over the debug probe" "$OUT" &&
   grep -qxF "tool.picotool_dir=$DIR/tools/picotool-2.2.0/lib/cmake/picotool" "$DIR/setup-state.txt" &&
   grep -qx "picotool.usb=no" "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

start "picotool with usb"
custom_args
SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" run --yes --stop-after 4 "${CUSTOM[@]}"
if [[ $RC == 0 ]] && grep -qF -- "--install" "$DIR/picotool-cmake.log" &&
   ! grep -qF -- "-DPICOTOOL_NO_LIBUSB" "$DIR/picotool-cmake.log" && grep -qx "picotool.usb=yes" "$DIR/setup-state.txt"
then
    pass
else
    fail "rc $RC"
fi

# PATH without any ninja: the picotool build must find the Ninja in tools/ninja-<version>/. Each folder of PATH with a
# ninja (the stubs, a system Ninja such as /usr/bin/ninja) is replaced by a folder with symbolic links to its other
# programs (Git Bash on Windows copies them), so only ninja is missing and everything else stays in PATH.
start "picotool build finds ninja from tools"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
mkdir -p -- "$DIR/tools/ninja-1.12.1"
cp -- "$STUBS/ninja" "$DIR/tools/ninja-1.12.1/ninja"
no_ninja=""
folders=0
IFS=: read -r -a dirs <<< "$PATH"
for d in "${dirs[@]}"; do
    if [[ ! -x $d/ninja ]]; then
        no_ninja+=":$d"
        continue
    fi
    folders=$((folders + 1))
    mkdir -p -- "$DIR/path $folders"
    for program in "$d"/*; do
        if [[ ${program##*/} != ninja && ${program##*/} != ninja.exe ]]; then
            ln -s -- "$program" "$DIR/path $folders/${program##*/}"
        fi
    done
    no_ninja+=":$DIR/path $folders"
done
PATH="${no_ninja#:}" run --yes --stop-after 4
ninja="$DIR/tools/ninja-1.12.1/ninja"
if [[ $RC == 0 ]] && grep -qF "Ninja 1.12.1 already in $DIR/tools/ninja-1.12.1" "$OUT" &&
   [[ "$(grep -c "^ninja in PATH: $ninja$" "$DIR/picotool-cmake.log")" == 3 ]] &&
   ! grep -q '^ninja in PATH: none$' "$DIR/picotool-cmake.log"; then
    pass
else
    fail "rc $RC: $(grep '^ninja in PATH' "$DIR/picotool-cmake.log" 2>/dev/null | sort -u | tr '\n' ' ')"
fi
# The links themselves (rm does not follow them), with the folders that hold them
for ((n = 1; n <= folders; n++)); do
    rm -rf -- "$DIR/path $n"
done
printf '      removed the folders path 1 to path %d with links to the programs of PATH in %s\n' "$folders" "$DIR"

# Interruption: kill -TERM while the picotool build runs, then the same command again
start "term during step 4 is logged"
custom_args
run --yes --stop-after 3 "${CUSTOM[@]}"
RC=0
SB_TEST_CMAKE_SLEEP=2 bash "$DIR/selfbus-setup.sh" --yes --stop-after 4 > "$OUT" 2>&1 < /dev/null &
pid=$!
for _ in $(seq 1 100); do
    if [[ -e $DIR/picotool-cmake.log.waiting ]]; then
        break
    fi
    sleep 0.1
done
kill -TERM "$pid"
wait "$pid" || RC=$?
if [[ $RC == 143 ]] && grep -qF "[4] interrupted in step 4 (TERM); start the script again to continue" "$DIR/setup.log" &&
   ! grep -qx 'done=4' "$DIR/setup-state.txt"; then
    OUT="$DIR.resume.out"
    run --yes --stop-after 4
    if [[ $RC == 0 ]] && grep -qF "continuing an earlier run, done steps: 0 1 2 3" "$OUT" &&
       grep -qx 'done=4' "$DIR/setup-state.txt"; then
        pass
    else
        fail "resume rc $RC"
    fi
else
    fail "rc $RC"
fi

start "int handler logs the step"
RC=0
(
    # shellcheck source=../selfbus-setup.sh
    source "$SETUP"
    SB_LOG="$DIR/setup.log"
    SB_STEP=6
    on_signal INT 130
) > "$OUT" 2>&1 || RC=$?
if [[ $RC == 130 ]] && grep -qF "[6] interrupted in step 6 (INT)" "$DIR/setup.log"; then
    pass
else
    fail "rc $RC"
fi

# A command that catches the signal and ends with an error code (ninja). On Linux bash then does not run the trap of
# the script; here the script ignores the signal instead, so only the output of run_logged can tell it. The signal goes
# to the process group as with Ctrl+C; set -m gives the script its own group.
for signal in INT TERM; do
    start "$signal during a command that catches it"
    cat > "$DIR/driver.sh" <<'EOF'
source "$1"
SB_LOG="$2/setup.log"
SB_STEP=4
trap '' "$3"
run_logged sh -c ': > "$1/waiting"; sleep 2; echo "build stopped"; exit 1' _ "$2" || die 2 "build failed"
EOF
    RC=0
    (
        set -m
        bash "$DIR/driver.sh" "$SETUP" "$DIR" "$signal" > "$OUT" 2>&1 < /dev/null &
        pid=$!
        for _ in $(seq 1 100); do
            if [[ -e $DIR/waiting ]]; then
                break
            fi
            sleep 0.1
        done
        kill -"$signal" -- "-$pid"
        wait "$pid"
    ) || RC=$?
    code=130
    if [[ $signal == TERM ]]; then
        code=143
    fi
    if [[ $RC == "$code" ]] && grep -qF "[4] interrupted in step 4 ($signal)" "$DIR/setup.log" &&
       grep -qF "build stopped" "$DIR/setup.log" && ! grep -qF "ERROR" "$DIR/setup.log"; then
        pass
    else
        fail "rc $RC"
    fi
done

# With INT ignored in the script only the command sees it, and ninja ends with 130 (with TERM 143); no signal reaches
# the reader. Any other exit code is an error of the command and ends in die.
for code in 130 143 2; do
    start "command that ends with $code"
    RC=0
    (
        # shellcheck source=../selfbus-setup.sh
        source "$SETUP"
        SB_LOG="$DIR/setup.log"
        SB_STEP=4
        run_logged sh -c 'echo "ninja: build stopped: interrupted by user."; exit "$1"' _ "$code" ||
            die 2 "build failed"
    ) > "$OUT" 2>&1 < /dev/null || RC=$?
    case $code in
        130) signal=INT ;;
        143) signal=TERM ;;
        *) signal="" ;;
    esac
    if ! grep -qF "build stopped: interrupted by user" "$DIR/setup.log"; then
        fail "rc $RC, no output of the command in setup.log"
    elif [[ -n $signal ]]; then
        if [[ $RC == "$code" ]] && grep -qF "[4] interrupted in step 4 ($signal)" "$DIR/setup.log" &&
           ! grep -qF "ERROR" "$DIR/setup.log"; then
            pass
        else
            fail "rc $RC"
        fi
    elif [[ $RC == 2 ]] && grep -qF "[4] ERROR: build failed" "$DIR/setup.log" &&
         ! grep -qF "interrupted in step" "$DIR/setup.log"; then
        pass
    else
        fail "rc $RC"
    fi
done

# 7b needs an image in each built configuration, whatever the number of variants. The workflow of the stub cmake ends
# with 0; like Ninja Multi-Config it writes build-<config>.ninja and the folder <config>/ for Release, Debug and
# RelWithDebInfo when it configures. It builds 3 Release images and in Debug: one image (1), a link output without an
# image (elf) or nothing (none: no configuration built). RelWithDebInfo stays empty, it is not built.
for debug in 1 elf none; do
    start "out8-bcu1 workflow with debug output $debug"
    out8="$DIR/apps/actuators/outputs/out8-bcu1"
    mkdir -p -- "$out8" "$DIR/arm gnu/bin" "$DIR/ninja"
    printf '{}\n' > "$out8/CMakePresets.json"
    printf '#!/bin/sh\n' > "$DIR/arm gnu/bin/arm-none-eabi-gcc"
    printf '#!/bin/sh\n' > "$DIR/ninja/ninja"
    cat > "$DIR/fake-cmake" <<'EOF'
#!/bin/sh
mkdir -p cmake-build/arm/CMakeFiles
for config in Release Debug RelWithDebInfo; do
    mkdir -p "cmake-build/arm/$config"
    : > "cmake-build/arm/build-$config.ninja"
done
case $SB_TEST_DEBUG in
    none) exit 0 ;;
    1) : > "cmake-build/arm/Debug/image 1.bin" ;;
    elf) : > "cmake-build/arm/Debug/image 1.elf" ;;
esac
for i in 1 2 3; do : > "cmake-build/arm/Release/image $i.bin"; done
EOF
    chmod +x "$DIR/arm gnu/bin/arm-none-eabi-gcc" "$DIR/ninja/ninja" "$DIR/fake-cmake"
    RC=0
    (
        # shellcheck source=../selfbus-setup.sh
        source "$SETUP"
        SB_LOG="$DIR/setup.log"
        SB_STEP=7
        SB_APPS_DIR="$DIR/apps"
        SB_TEST_DEBUG=$debug check_out8 "$DIR/fake-cmake" "$DIR/arm gnu" "$DIR/ninja"
    ) > "$OUT" 2>&1 < /dev/null || RC=$?
    case $debug in
        elf) expect 1 "(b) FAIL: no Debug image in cmake-build/arm/Debug" ;;
        none) expect 1 "(b) FAIL: no configuration built in cmake-build/arm" ;;
        *)
            if grep -qF "FAIL" "$OUT" || ! grep -qF "(b) 3 Release images" "$OUT"; then
                fail "FAIL or no count with an image in each configuration"
            else
                expect 0 "(b) PASS"
            fi
            ;;
    esac
done

# IDE: VS Code and its extensions from the fixtures
start "profile without ide pins names ide none"
run --yes --dry-run --profile selfbus
if [[ $RC == 0 ]] && grep -qF "may not have the IDE pins in script/tool-pins.txt yet; step 5 then stops" "$OUT"; then
    OUT="$DIR.none.out"
    run --yes --dry-run --profile selfbus --ide none
    if [[ $RC == 0 ]] && ! grep -qF "may not have the IDE pins" "$OUT"; then pass; else fail "warning with ide none"; fi
else
    fail "rc $RC"
fi

start "ide none sets up no ide"
custom_args
run --yes --stop-after 5 --ide none "${CUSTOM[@]}"
if [[ $RC == 0 && ! -e $DIR/downloads && ! -e $DIR/workspace ]] && ! compgen -G "$DIR/tools/vscode-*" > /dev/null &&
   grep -qF "[5] IDE: none (--ide none); use selfbus-env.sh with CMake" "$OUT" && grep -qx 'option.ide=none' \
       "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

start "vscode in a dry run"
custom_args
run --yes --stop-after 4 "${CUSTOM[@]}"
OUT="$DIR.dry.out"
run --yes --dry-run --ide vscode
if [[ $RC == 0 && ! -e $DIR/tools/vscode-1.99.0 && ! -e $DIR/downloads ]] &&
   grep -qF "[5] plan: download $SB_SETUP_FAKE_VSCODE_BASE_URL/code-stable-x64-1.tar.gz (SHA-256 " "$OUT" &&
   grep -qF "and extract it to $DIR/tools/vscode-1.99.0, portable mode (data/ in that folder)" "$OUT" &&
   grep -qF "[5] plan: code --install-extension test.dep-1.0.0.vsix (test.dep 1.0.0, SHA-256 checked)" "$OUT" &&
   grep -A 1 -F "test.dep-1.0.0.vsix" "$OUT" | grep -qF "test.main-2.0.0.vsix"; then
    pass
else
    fail "rc $RC"
fi

start "vscode with stubs"
custom_args
run --yes --stop-after 5 --ide vscode "${CUSTOM[@]}"
code="$DIR/tools/vscode-1.99.0"
if [[ $RC == 0 && -x $code/bin/code && ! -e $DIR/tools/.extract ]] &&
   [[ "$(cat "$code/data/extensions.txt")" == $'test.dep@1.0.0\ntest.main@2.0.0' ]] &&
   grep -qF '"update.mode": "none"' "$code/data/user-data/User/settings.json" &&
   grep -qF '"extensions.autoUpdate": "off"' "$code/data/user-data/User/settings.json" &&
   grep -qF '"telemetry.telemetryLevel": "off"' "$code/data/user-data/User/settings.json" &&
   grep -qF '"cmake.enableAutomaticKitScan": false' "$code/data/user-data/User/settings.json" &&
   json_valid "$code/data/user-data/User/settings.json" &&
   grep -qxF "tool.vscode=$code" "$DIR/setup-state.txt" && grep -qx 'option.ide=vscode' "$DIR/setup-state.txt" &&
   [[ ! -e $DIR/downloads/code-stable-x64-1.tar.gz && -f $DIR/downloads/test.main-2.0.0.vsix ]] &&
   grep -qF "[5] extension test.main 2.0.0 installed" "$OUT"; then
    pass
else
    fail "rc $RC"
fi
VSCODEDIR="$DIR"

# One line each in settings.json of the portable VS Code; the caches of the C/C++ extension in data/cpptools/
cpptools="$VSCODEDIR/tools/vscode-1.99.0/data/cpptools"
while read -r key value; do
    start "vscode setting $key"
    if grep -qxF -e "    \"$key\": $value," -e "    \"$key\": $value" \
            "$VSCODEDIR/tools/vscode-1.99.0/data/user-data/User/settings.json" && [[ -d $cpptools/browse ]]; then
        pass
    else
        fail "no \"$key\": $value"
    fi
done <<EOF
extensions.autoUpdate "off"
extensions.ignoreRecommendations true
C_Cpp.intelliSenseCachePath "$cpptools"
C_Cpp.default.browse.databaseFilename "$cpptools/browse/\${workspaceFolderBasename}.browse.vc.db"
chat.disableAIFeatures true
EOF

start "vscode again keeps its extensions"
DIR="$VSCODEDIR"
OUT="$DIR.again.out"
run --yes --restart --stop-after 5 --ide vscode "${CUSTOM[@]}"
if [[ $RC == 0 && "$(wc -l < "$DIR/tools/vscode-1.99.0/data/extensions.txt")" == 2 ]] &&
   grep -qF "[5] VS Code 1.99.0 already in" "$OUT" &&
   grep -qF "[5] extension test.dep 1.0.0 already installed" "$OUT" &&
   grep -qF "[5] extension test.main 2.0.0 already installed" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# settings.json is written only if it is missing; a run again leaves it byte for byte
start "vscode again keeps settings.json"
DIR="$VSCODEDIR"
OUT="$DIR.settings.out"
settings="$DIR/tools/vscode-1.99.0/data/user-data/User/settings.json"
cp -- "$settings" "$DIR/settings.json.before"
run --yes --restart --stop-after 5 --ide vscode "${CUSTOM[@]}"
if [[ $RC == 0 ]] && cmp -s -- "$settings" "$DIR/settings.json.before" &&
   grep -qF "[5] existing settings.json kept, it has all keys of the setup" "$OUT" &&
   grep -qx 'ide.settings_missing=' "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC or settings.json changed"
fi

start "vscode wrong hash stops before extracting"
custom_args
run --yes --stop-after 4 "${CUSTOM[@]}"
sed -i "s/^VSCODE_LINUX_X86_64_SHA256=.*/VSCODE_LINUX_X86_64_SHA256=$zeros/" \
    "$DIR/repos/software-arm-lib/script/tool-pins.txt"
run --yes --stop-after 5 --ide vscode
if [[ $RC == 2 && ! -e $DIR/tools/vscode-1.99.0 && ! -e $DIR/tools/.extract ]] &&
   [[ ! -e $DIR/downloads/code-stable-x64-1.tar.gz ]] && grep -qF "Nothing extracted" "$OUT" &&
   ! grep -qx 'done=5' "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

start "vsix wrong hash stops before the install"
custom_args
run --yes --stop-after 4 "${CUSTOM[@]}"
sed -i "s/^VSCODE_EXT_MAIN_LINUX_X86_64_SHA256=.*/VSCODE_EXT_MAIN_LINUX_X86_64_SHA256=$zeros/" \
    "$DIR/repos/software-arm-lib/script/tool-pins.txt"
run --yes --stop-after 5 --ide vscode
if [[ $RC == 2 && "$(cat "$DIR/tools/vscode-1.99.0/data/extensions.txt")" == "test.dep@1.0.0" ]] &&
   [[ ! -e $DIR/downloads/test.main-2.0.0.vsix ]] && grep -qF "SHA-256 of test.main-2.0.0.vsix is" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# IDE: CLion from the fixture
start "clion in a dry run"
custom_args
run --yes --stop-after 4 "${CUSTOM[@]}"
OUT="$DIR.dry.out"
run --yes --dry-run --ide clion
if [[ $RC == 0 && ! -e $DIR/tools/clion-9.9.9 && ! -e $DIR/downloads ]] &&
   grep -qF "[5] plan: download $SB_SETUP_FAKE_CLION_BASE_URL/CLion-9.9.9.tar.gz (SHA-256 " "$OUT" &&
   grep -qF "and extract it to $DIR/tools/clion-9.9.9" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "clion with stubs"
custom_args
run --yes --stop-after 5 --ide clion "${CUSTOM[@]}"
if [[ $RC == 0 && -x $DIR/tools/clion-9.9.9/bin/clion.sh && ! -e $DIR/tools/vscode-1.99.0 ]] &&
   [[ -z "$(find "$DIR/repos" -name .idea)" ]] &&
   grep -qxF "tool.clion=$DIR/tools/clion-9.9.9" "$DIR/setup-state.txt" &&
   [[ ! -e $DIR/downloads/CLion-9.9.9.tar.gz ]] &&
   grep -qF "[5] CLion 9.9.9 extracted to $DIR/tools/clion-9.9.9" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "clion wrong hash stops before extracting"
custom_args
run --yes --stop-after 4 "${CUSTOM[@]}"
sed -i "s/^CLION_LINUX_X86_64_SHA256=.*/CLION_LINUX_X86_64_SHA256=$zeros/" \
    "$DIR/repos/software-arm-lib/script/tool-pins.txt"
run --yes --stop-after 5 --ide clion
if [[ $RC == 2 && ! -e $DIR/tools/clion-9.9.9 && ! -e $DIR/downloads/CLion-9.9.9.tar.gz ]] &&
   grep -qF "Nothing extracted" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# Workspace in workspace/ of the setup folder
CASE="json strings"
OUT=""
# shellcheck disable=SC2016
if [[ "$(bash -c 'source "$1"; json_string "a \"b\" c\\d"' _ "$SETUP")" == '"a \"b\" c\\d"' ]] &&
   printf '{"a": [1, 2]}\n' > "$WORK/valid.json" && printf '{"a": 1, // comment\n}\n' > "$WORK/comment.json" &&
   json_valid "$WORK/valid.json" && ! json_valid "$WORK/comment.json" 2> /dev/null; then
    pass
else
    fail "json_string or json_valid wrong"
fi

# The last line of a run that passed: without skipped steps (a first complete run) as before, otherwise the steps of
# the earlier run; a full run that passes needs real tools, so the line is checked here alone
CASE="finish line names the skipped steps"
OUT=""
# shellcheck disable=SC2016
finish_none=$(bash -c 'source "$1"; finish_line' _ "$SETUP")
# shellcheck disable=SC2016
finish_one=$(bash -c 'source "$1"; SB_SKIPPED=(7); finish_line' _ "$SETUP")
# shellcheck disable=SC2016
finish_some=$(bash -c 'source "$1"; SB_SKIPPED=(0 1 2 4 6 7); finish_line' _ "$SETUP")
if [[ $finish_none == "setup finished: all checks PASS" ]] &&
   [[ $finish_one == "setup finished: all checks PASS (step 7 from an earlier run, not checked again; run with"* ]] &&
   [[ $finish_one == *"--restart to check it again)" ]] &&
   [[ $finish_some == "setup finished: all checks PASS (steps 0-2, 4, 6-7 from an earlier run, not checked again;"* ]]
then
    pass
else
    fail "'$finish_none' '$finish_one' '$finish_some'"
fi

start "vscode workspace"
custom_args
SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" \
    run --yes --stop-after 5 --ide vscode "${CUSTOM[@]}"
ws="$DIR/workspace"
lib="$DIR/repos/software-arm-lib"
openocd="$DIR/tools/openocd-0.12.0-7"
elf='${command:cmake.launchTargetPath}'
if [[ $RC == 0 && -x $ws/code.sh ]] &&
   json_valid "$ws/selfbus.code-workspace" "$ws/.vscode/tasks.json" "$ws/.vscode/launch.json" &&
   grep -qF "{\"name\": \"software-arm-lib\", \"path\": \"$lib\"}" "$ws/selfbus.code-workspace" &&
   grep -qF "\"path\": \"$DIR/repos/software-arm-incubation\"}" "$ws/selfbus.code-workspace" &&
   grep -qF '"cmake.exportCompileCommandsFile": true' "$ws/selfbus.code-workspace" &&
   grep -qF '"C_Cpp.default.compileCommands": [' "$ws/selfbus.code-workspace" &&
   grep -qF "\"command\": \"$DIR/tools/picotool-2.2.0/bin/picotool\"" "$ws/.vscode/tasks.json" &&
   grep -qF "\"args\": [\"load\", \"-x\", \"$elf\"]" "$ws/.vscode/tasks.json" &&
   grep -qF "\"command\": \"$openocd/bin/openocd\"" "$ws/.vscode/tasks.json" &&
   grep -qF "\"-f\", \"$lib/openocd/sbdap_pico2.cfg\", \"-c\", \"program {$elf} verify reset exit\"]" \
       "$ws/.vscode/tasks.json" &&
   grep -qF '"servertype": "openocd"' "$ws/.vscode/launch.json" &&
   grep -qF "\"executable\": \"$elf\"" "$ws/.vscode/launch.json" &&
   grep -qF "\"configFiles\": [\"$lib/openocd/sbdap_pico2.cfg\"]" "$ws/.vscode/launch.json" &&
   grep -qF "\"gdbPath\": \"$lib/.toolchain/arm-gnu-toolchain-14.2.rel1/bin/arm-none-eabi-gdb\"" \
       "$ws/.vscode/launch.json" &&
   [[ -z "$(git -C "$lib" status --porcelain)" && -z "$(git -C "$DIR/repos/software-arm-incubation" status \
       --porcelain)" ]]; then
    pass
else
    fail "rc $RC"
fi
WSDIR="$DIR"

# The starter loads selfbus-env.sh and passes the workspace and its own arguments, paths with spaces stay whole
start "vscode starter"
DIR="$WSDIR"
OUT="$DIR.starter.out"
RC=0
"$DIR/workspace/code.sh" > "$OUT" 2>&1 || RC=$?
if [[ $RC == 1 ]] && grep -qF "$DIR/selfbus-env.sh is missing, run selfbus-setup.sh to the end first" "$OUT"; then
    printf 'export SB_TEST_ENV="loaded from env"\n' > "$DIR/selfbus-env.sh"
    RC=0
    "$DIR/workspace/code.sh" --new-window "a b" > "$OUT" 2>&1 || RC=$?
    expected=$(printf '%s\n' "$DIR/workspace/selfbus.code-workspace" --new-window "a b" "env loaded from env")
    if [[ $RC == 0 && "$(cat "$DIR/tools/vscode-1.99.0/data/start.log")" == "$expected" ]]; then
        pass
    else
        fail "rc $RC: $(cat "$DIR/tools/vscode-1.99.0/data/start.log" 2>&1)"
    fi
else
    fail "rc $RC without selfbus-env.sh"
fi

# The folders of the workspace in their order, one path per line
workspace_folders() {
    grep -o '"path": "[^"]*"' "$1" | sed 's/^"path": "//; s/"$//'
}

# CMake Tools takes only the root of a folder: each project folder has a CMakePresets.json, the roots of the
# repositories and the setup folder have none and no CMakeLists.txt, presets only where they are ("auto")
start "workspace folders are the preset projects"
custom_args
run --yes --stop-after 4 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
apps="$DIR/repos/software-arm-incubation"
for project in rp2350-smoke rp2350-knx-bcu1; do
    mkdir -p -- "$lib/examples/$project"
    printf '{}\n' > "$lib/examples/$project/CMakePresets.json"
done
run --yes --stop-after 5 --ide vscode
ws="$DIR/workspace/selfbus.code-workspace"
expected=$(printf '%s\n' "$apps/actuators/outputs/out8-bcu1" "$lib/examples/rp2350-smoke" \
    "$lib/examples/rp2350-knx-bcu1" "$lib" "$apps" .)
missing=""
while IFS= read -r folder; do
    case $folder in
        "$lib" | "$apps" | .) ;;
        *) [[ -f $folder/CMakePresets.json ]] || missing+=" $folder" ;;
    esac
done < <(workspace_folders "$ws")
if [[ $RC == 0 && -z $missing && "$(workspace_folders "$ws")" == "$expected" ]] && json_valid "$ws" &&
   [[ ! -e $lib/CMakePresets.json && ! -e $lib/CMakeLists.txt && ! -e $apps/CMakePresets.json ]] &&
   grep -qF '{"name": "out8-bcu1", "path": ' "$ws" && grep -qF '"cmake.useCMakePresets": "auto"' "$ws" &&
   grep -qF '"cmake.ignoreCMakeListsMissing": true' "$ws" &&
   ! grep -qF '"files.exclude"' "$ws" && ! grep -qF "WARNING" "$OUT"; then
    pass
else
    fail "rc $RC, without presets:$missing, folders: $(workspace_folders "$ws" | tr '\n' ' ')"
fi
PRESETDIR="$DIR"

# No preset question on open (CMake Tools cannot preselect one): C/C++ takes the compile_commands.json of step 7, the
# RP2350 preset of each project; without the RP2350 part the arm preset of out8-bcu1
start "code completion from the build check"
DIR="$PRESETDIR"
ws="$DIR/workspace/selfbus.code-workspace"
lib="$DIR/repos/software-arm-lib"
out8="$DIR/repos/software-arm-incubation/actuators/outputs/out8-bcu1"
expected="\"C_Cpp.default.compileCommands\": [\"$out8/cmake-build/rp2350-pico2/compile_commands.json\", "
expected+="\"$lib/examples/rp2350-smoke/cmake-build/rp2350-pico2/compile_commands.json\", "
expected+="\"$lib/examples/rp2350-knx-bcu1/cmake-build/rp2350-pico2/compile_commands.json\"]"
# The last setting, without a comma
if grep -qF '"cmake.configureOnOpen": false' "$ws" && grep -qxF "        $expected" "$ws" &&
   ! grep -qF "configurationProvider" "$ws"; then
    OUT="$DIR.no-rp.out"
    run --yes --restart --stop-after 5 --ide vscode --no-rp "${CUSTOM[@]}"
    if [[ $RC == 0 ]] && json_valid "$ws" &&
       grep -qxF "        \"C_Cpp.default.compileCommands\": [\"$out8/cmake-build/arm/compile_commands.json\"]" \
           "$ws"; then
        pass
    else
        fail "rc $RC with no-rp: $(grep -F compileCommands "$ws")"
    fi
else
    fail "$(grep -F compileCommands "$ws")"
fi

start "workspace leaves out projects without presets"
custom_args
run --yes --stop-after 5 --ide vscode "${CUSTOM[@]}"
ws="$DIR/workspace/selfbus.code-workspace"
lib="$DIR/repos/software-arm-lib"
if [[ $RC == 0 && "$(workspace_folders "$ws" | wc -l)" == 4 ]] && json_valid "$ws" &&
   grep -qF "WARNING: $lib/examples/rp2350-smoke has no CMakePresets.json, it is not a folder of the" "$OUT" &&
   grep -qF "WARNING: $lib/examples/rp2350-knx-bcu1 has no CMakePresets.json" "$OUT"; then
    OUT="$DIR.no-rp.out"
    run --yes --restart --stop-after 5 --ide vscode --no-rp "${CUSTOM[@]}"
    if [[ $RC == 0 ]] && ! grep -qF "rp2350" "$ws" && ! grep -qF "WARNING: $lib/examples" "$OUT"; then
        pass
    else
        fail "rc $RC with no-rp"
    fi
else
    fail "rc $RC"
fi

start "vscode workspace without rp and debug"
custom_args
run --yes --stop-after 5 --ide vscode --no-rp --no-debug "${CUSTOM[@]}"
ws="$DIR/workspace"
if [[ $RC == 0 ]] && json_valid "$ws/selfbus.code-workspace" "$ws/.vscode/tasks.json" "$ws/.vscode/launch.json" &&
   grep -qF '"tasks": []' "$ws/.vscode/tasks.json" && grep -qF '"configurations": []' "$ws/.vscode/launch.json"; then
    pass
else
    fail "rc $RC"
fi

start "vscode workspace without debug"
custom_args
SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" \
    run --yes --stop-after 5 --ide vscode --no-debug "${CUSTOM[@]}"
ws="$DIR/workspace"
if [[ $RC == 0 ]] && json_valid "$ws/.vscode/tasks.json" "$ws/.vscode/launch.json" &&
   grep -qF '"label": "RP2350: flash over USB (BOOTSEL, picotool load -x)"' "$ws/.vscode/tasks.json" &&
   ! grep -qF "openocd" "$ws/.vscode/tasks.json" && grep -qF '"configurations": []' "$ws/.vscode/launch.json"; then
    pass
else
    fail "rc $RC"
fi

start "clion workspace and starter"
custom_args
run --yes --stop-after 5 --ide clion "${CUSTOM[@]}"
printf 'export SB_TEST_ENV=clion\n' > "$DIR/selfbus-env.sh"
RC2=0
"$DIR/workspace/clion.sh" "a b" > "$DIR.starter.out" 2>&1 || RC2=$?
if [[ $RC == 0 && $RC2 == 0 && ! -e $DIR/workspace/selfbus.code-workspace && ! -e $DIR/workspace/.vscode ]] &&
   [[ "$(cat "$DIR/tools/clion-9.9.9/start.log")" == $'a b\nenv clion' ]] &&
   grep -qF "[5] wrote $DIR/workspace/clion.sh" "$OUT"; then
    pass
else
    fail "rc $RC, starter $RC2"
fi

# IDE: MCUXpresso with the dummy installer (make_mcuxpresso_fixture), never the file of NXP. /usr/local is
# "<test>/usr local"; the stub sudo notes each call in sudo-marker and runs only the installer (./<file>), the stub
# dpkg names the package of an existing folder, the stub dpkg-query the packages of NXP's installer as on Ubuntu 24.04
# (lpcscrypt only removed, rc).
make_mcuxpresso_stubs() {
    mkdir -p -- "$DIR/stub bin"
    printf '#!/bin/sh\necho "sudo $*" >> "%s/sudo-marker"\ncase $1 in ./*) exec "$@" ;; esac\n' "$DIR" \
        > "$DIR/stub bin/sudo"
    printf '#!/bin/sh\nif [ "$1" = -S ] && [ -d "$3" ]; then echo "mcuxpressoide-test: $3"; else exit 1; fi\n' \
        > "$DIR/stub bin/dpkg"
    cat > "$DIR/stub bin/dpkg-query" <<'EOF'
#!/bin/sh
printf '%s\n' "ii  linkserver_25.6.131" "ii  mcu-link_installer_3.160" "rc  lpcscrypt" "ii  jlink"
EOF
    chmod +x "$DIR/stub bin/sudo" "$DIR/stub bin/dpkg" "$DIR/stub bin/dpkg-query"
}

# Steps 0 to 4 with --yes, then the stubs; step 5 with --ide mcuxpresso runs without --yes (mcuxpresso_run)
mcuxpresso_prepare() {
    custom_args
    run --yes --stop-after 4 "${CUSTOM[@]}"
    make_mcuxpresso_stubs
    MCUX_FILE="mcuxpressoide-25.6.136.x86_64.deb.bin"
    MCUX_DIR="$DIR/usr local/mcuxpressoide-25.6.136"
}

# mcuxpresso_run <input> <option> ...: the copy of the script with the stubs and the fake /usr/local
mcuxpresso_run() {
    local input=$1
    shift
    PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_USR_LOCAL="$DIR/usr local" run_input "$input" "$@"
}

# The dummy installer in downloads/, like after the download of the developer
mcuxpresso_download() {
    mkdir -p -- "$DIR/downloads"
    cp -- "$FIX_MCUX/$MCUX_FILE" "$DIR/downloads/"
}

start "mcuxpresso in a dry run"
mcuxpresso_prepare
OUT="$DIR.dry.out"
mcuxpresso_run '' --dry-run --ide mcuxpresso
if [[ $RC == 0 && ! -e $DIR/usr\ local && ! -e $DIR/downloads && ! -e $DIR/sudo-marker ]] &&
   grep -qF "[5] plan: wait for downloads/$MCUX_FILE (download with an NXP account), check its size" "$OUT" &&
   grep -qF "[5] plan: after a question sudo apt-get install libncurses6 libncursesw6 and sudo ./$MCUX_FILE" "$OUT" &&
   grep -qF "NXP installs to $MCUX_DIR" "$OUT" &&
   grep -qF "[5] plan: workspace/mcuxpresso-ws/: import sblib, vendor/CMSIS_CORE_LPC11xx, logging and" "$OUT" &&
   [[ ! -e $DIR/workspace ]]; then
    pass
else
    fail "rc $RC"
fi

start "mcuxpresso installs after yes"
mcuxpresso_prepare
mcuxpresso_download
mcuxpresso_run 'y\n' --stop-after 5 --ide mcuxpresso
if [[ $RC == 0 && -x $MCUX_DIR/ide/mcuxpressoide ]] &&
   [[ "$(cat "$DIR/sudo-marker")" == "sudo apt-get install -y -- libncurses6 libncursesw6"$'\n'"sudo ./$MCUX_FILE" ]] &&
   [[ "$(cat "$DIR/usr local/installer.log")" == "started in $DIR/downloads"$'\n'"input: none" ]] &&
   grep -qF "[5] downloads/$MCUX_FILE: size and SHA-256 match the pins" "$OUT" &&
   grep -qF "[5]   cd $(printf '%q' "$DIR/downloads") && sudo ./$MCUX_FILE" "$OUT" &&
   grep -qF "read it and accept it yourself, the setup sends no input" "$OUT" &&
   grep -qF "[5] NXP's installer may also install with apt and dpkg: libpython3.8 (from a package source" "$OUT" &&
   grep -A 1 -F "[5] MCUXpresso IDE 25.6.136 installed to" "$OUT" | grep -qF "WARNING: libpython3.8 is missing" &&
   [[ $(grep -c "libpython3.8 is missing" "$OUT") == 1 ]] &&
   grep -qF "Run these commands now (sudo)? (y/N) -> y" "$DIR/setup.log" &&
   grep -qxF "mcuxpresso.companions=linkserver_25.6.131 mcu-link_installer_3.160 jlink" "$DIR/setup-state.txt" &&
   grep -qxF "tool.mcuxpresso=$MCUX_DIR" "$DIR/setup-state.txt" &&
   grep -qxF "mcuxpresso.package=mcuxpressoide-test" "$DIR/setup-state.txt" &&
   grep -qxF "mcuxpresso.installed=by this setup" "$DIR/setup-state.txt" && grep -qx 'done=5' "$DIR/setup-state.txt"
then
    pass
else
    fail "rc $RC"
fi

# The installed libraries are not asked for again; with libpython3.8 there is no warning
start "mcuxpresso with its libraries installed"
mcuxpresso_prepare
mcuxpresso_download
SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS libncurses6 libncursesw6 libpython3.8" \
    mcuxpresso_run 'y\n' --stop-after 5 --ide mcuxpresso
if [[ $RC == 0 && "$(cat "$DIR/sudo-marker")" == "sudo ./$MCUX_FILE" ]] && ! grep -qF "WARNING: libpython3.8" "$OUT" &&
   ! grep -qx 'mcuxpresso.libpython=missing' "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

# A wrong file stops before sudo: the size first, then the SHA-256 (same size, other content)
start "mcuxpresso wrong size stops before sudo"
mcuxpresso_prepare
mcuxpresso_download
printf 'x' >> "$DIR/downloads/$MCUX_FILE"
mcuxpresso_run 'y\n' --stop-after 5 --ide mcuxpresso
if [[ $RC == 2 && ! -e $DIR/sudo-marker && ! -e $DIR/usr\ local/installer.log ]] &&
   grep -qF "ERROR: downloads/$MCUX_FILE has $(stat -c %s -- "$DIR/downloads/$MCUX_FILE") bytes, expected" "$OUT" &&
   ! grep -qF "Run these commands now" "$OUT"; then
    pass
else
    fail "rc $RC or sudo was called"
fi

start "mcuxpresso wrong hash stops before sudo"
mcuxpresso_prepare
mcuxpresso_download
sed -i 's/dummy of the MCUXpresso/Dummy of the MCUXpresso/' "$DIR/downloads/$MCUX_FILE"
mcuxpresso_run 'y\n' --stop-after 5 --ide mcuxpresso
if [[ $RC == 2 && ! -e $DIR/sudo-marker && ! -e $DIR/usr\ local/installer.log ]] &&
   grep -qF "ERROR: SHA-256 of downloads/$MCUX_FILE is $(hash_of "$DIR/downloads/$MCUX_FILE"), expected" "$OUT" &&
   ! grep -qF "size and SHA-256 match" "$OUT" && ! grep -qF "Run these commands now" "$OUT"; then
    pass
else
    fail "rc $RC or sudo was called"
fi

# The file is checked again after the question, right before chmod +x: here the stub sudo exchanges it (same size)
# while apt-get runs, as a second download could while the question waits
start "mcuxpresso file exchanged after the question stops before the installer"
mcuxpresso_prepare
mcuxpresso_download
printf '#!/bin/sh\necho "sudo $*" >> %q\ncase $1 in\n    apt-get) sed -i "s/dummy of/Dummy of/" %q ;;\n' \
    "$DIR/sudo-marker" "$DIR/downloads/$MCUX_FILE" > "$DIR/stub bin/sudo"
printf '    ./*) exec "$@" ;;\nesac\n' >> "$DIR/stub bin/sudo"
mcuxpresso_run 'y\n' --stop-after 5 --ide mcuxpresso
checked=$(grep -cF "size and SHA-256 match the pins" "$OUT") || true
if [[ $RC == 2 && $checked == 1 && ! -e $DIR/usr\ local/installer.log ]] &&
   [[ "$(cat "$DIR/sudo-marker")" == "sudo apt-get install -y -- libncurses6 libncursesw6" ]] &&
   grep -qF "ERROR: SHA-256 of downloads/$MCUX_FILE is $(hash_of "$DIR/downloads/$MCUX_FILE"), expected" "$OUT"; then
    pass
else
    fail "rc $RC, checked $checked times, or the installer ran"
fi

# A symbolic link in downloads/ is refused (its target could change after the check); Git Bash on Windows copies
# instead of linking, there the case is skipped
start "mcuxpresso refuses a symbolic link"
mcuxpresso_prepare
mkdir -p -- "$DIR/downloads"
ln -s -- "$FIX_MCUX/$MCUX_FILE" "$DIR/downloads/$MCUX_FILE" 2> /dev/null || true
if [[ ! -L $DIR/downloads/$MCUX_FILE ]]; then
    skip "ln -s creates no symbolic link on this system"
else
    mcuxpresso_run 'y\n' --stop-after 5 --ide mcuxpresso
    if [[ $RC == 2 && ! -e $DIR/sudo-marker ]] &&
       grep -qF "ERROR: downloads/$MCUX_FILE is a symbolic link; copy the file itself" "$OUT"; then
        pass
    else
        fail "rc $RC or sudo was called"
    fi
    # The link itself, not the installer of the fixtures
    rm -f -- "$DIR/downloads/$MCUX_FILE"
    printf '      removed the link %s to %s\n' "$DIR/downloads/$MCUX_FILE" "$FIX_MCUX/$MCUX_FILE"
fi

start "mcuxpresso without an answer runs no sudo"
mcuxpresso_prepare
mcuxpresso_download
mcuxpresso_run '' --stop-after 5 --ide mcuxpresso
if [[ $RC == 2 && ! -e $DIR/sudo-marker && ! -e $MCUX_DIR ]] && grep -qF "no answer, taken as no" "$OUT" &&
   grep -qF "ERROR: MCUXpresso IDE not installed: run the commands above yourself" "$OUT"; then
    pass
else
    fail "rc $RC or sudo was called"
fi

start "mcuxpresso enter runs no sudo"
mcuxpresso_prepare
mcuxpresso_download
mcuxpresso_run '\n' --stop-after 5 --ide mcuxpresso
if [[ $RC == 2 && ! -e $DIR/sudo-marker ]] && grep -qF "(y/N) -> n" "$DIR/setup.log"; then
    pass
else
    fail "rc $RC or sudo was called"
fi

# Waiting for the download: Enter looks again, q stops; --resume continues with the IDE of that run
start "mcuxpresso q while waiting and resume"
mcuxpresso_prepare
mcuxpresso_run '\nq\n' --stop-after 5 --ide mcuxpresso
rc_wait=$RC
waiting=$(grep -cF "[5] $DIR/downloads/$MCUX_FILE not found yet" "$OUT") || true
if [[ $rc_wait == 2 && $waiting == 1 && ! -e $DIR/sudo-marker ]] &&
   grep -qF "  2. download exactly $MCUX_FILE (Linux)" "$OUT" &&
   grep -qF "put it there and continue with: bash selfbus-setup.sh --resume" "$OUT" &&
   grep -qx 'option.ide=mcuxpresso' "$DIR/setup-state.txt"; then
    mcuxpresso_download
    OUT="$DIR.resume.out"
    mcuxpresso_run 'y\n' --resume --stop-after 5
    if [[ $RC == 0 && -x $MCUX_DIR/ide/mcuxpressoide ]] && grep -qF "sudo ./$MCUX_FILE" "$DIR/sudo-marker"; then
        pass
    else
        fail "resume: rc $RC"
    fi
else
    fail "waiting: rc $rc_wait, $waiting times not found"
fi

start "mcuxpresso no input while waiting stops"
mcuxpresso_prepare
mcuxpresso_run '' --stop-after 5 --ide mcuxpresso
expect 2 "stopped while waiting for downloads/mcuxpressoide-25.6.136.x86_64.deb.bin"

start "resume without an earlier run"
run --resume --dry-run
expect 2 "--resume: there is no earlier run in $DIR"

start "resume and restart"
run --resume --restart --dry-run
expect 2 "--resume continues the earlier run, --restart starts again: choose one"

# NXP installs to /usr/local/mcuxpressoide-<version>: if it is there, nothing is downloaded or run with sudo
start "mcuxpresso already installed runs no sudo"
mcuxpresso_prepare
mkdir -p -- "$MCUX_DIR/ide"
cp -- "$FIX_MCUX/mcuxpressoide" "$MCUX_DIR/ide/mcuxpressoide"
chmod +x "$MCUX_DIR/ide/mcuxpressoide"
mcuxpresso_run '' --stop-after 5 --ide mcuxpresso
if [[ $RC == 0 && ! -e $DIR/sudo-marker && ! -e $DIR/downloads/$MCUX_FILE ]] &&
   grep -qF "[5] MCUXpresso IDE 25.6.136 already in $MCUX_DIR, nothing installed" "$OUT" &&
   grep -qxF "mcuxpresso.installed=before this setup" "$DIR/setup-state.txt" &&
   grep -qxF "tool.mcuxpresso=$MCUX_DIR" "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC or sudo was called"
fi

start "mcuxpresso license not accepted"
mcuxpresso_prepare
mcuxpresso_download
SB_TEST_LICENSE_DECLINED=1 mcuxpresso_run 'y\n' --stop-after 5 --ide mcuxpresso
expect 2 "the installer ended with 1, but $MCUX_DIR/ide/mcuxpressoide is missing (license not accepted"

# The MCUXpresso workspace: the projects of the clones imported headless without a copy, the import rewrites of the
# library reset with git checkout (only files without changes of the developer), the starter with SWT_GTK3=0
start "mcuxpresso workspace imports without a copy"
mcuxpresso_prepare
mcuxpresso_download
mcuxpresso_run 'y\n' --stop-after 5 --ide mcuxpresso
MCUX_LIB="$DIR/repos/software-arm-lib"
MCUX_WS="$DIR/workspace/mcuxpresso-ws"
MCUX_PROJECTS="$MCUX_WS/.metadata/.plugins/org.eclipse.core.resources/.projects"
expected="-nosplash --launcher.suppressErrors -application org.eclipse.cdt.managedbuilder.core.headlessbuild"
expected+=" -data $MCUX_WS -import $MCUX_LIB/sblib -import $MCUX_LIB/vendor/CMSIS_CORE_LPC11xx"
expected+=" -import $MCUX_LIB/logging -import $DIR/repos/software-arm-incubation/actuators/outputs/out8-bcu1"
if [[ $RC == 0 && -d $MCUX_PROJECTS/sblib && -d $MCUX_PROJECTS/CMSIS_CORE_LPC11xx && -d $MCUX_PROJECTS/logger &&
      -d $MCUX_PROJECTS/out8-bcu1 && "$(ls -A "$MCUX_WS")" == .metadata ]] &&
   [[ "$(cat "$MCUX_PROJECTS/sblib/location")" == "$MCUX_LIB/sblib" ]] &&
   grep -qxF -- "$expected" "$MCUX_DIR/ide/calls.log" &&
   [[ -z "$(git -C "$MCUX_LIB" status --porcelain)" ]] &&
   grep -qF "[5] reset the import change of vendor/CMSIS_CORE_LPC11xx/.cproject" "$OUT" &&
   grep -qF "[5] reset the import change of logging/.cproject" "$OUT" &&
   grep -qF "[5] reset the import change of actuators/outputs/out8-bcu1/.cproject" "$OUT" &&
   [[ -z "$(git -C "$DIR/repos/software-arm-incubation" status --porcelain)" ]] &&
   grep -qF "[5] reset the import change of sblib/.cproject" "$OUT" &&
   grep -qF "[5] wrote $DIR/workspace/mcuxpresso.sh" "$OUT"; then
    pass
else
    fail "rc $RC"
fi
MCUX_DONE="$DIR"

# A second run of step 5 finds the IDE and the projects: no sudo, no second import
start "mcuxpresso workspace again imports nothing"
DIR="$MCUX_DONE"
OUT="$DIR.again.out"
rm -f -- "$DIR/sudo-marker"
sed -i '/^done=5$/d' "$DIR/setup-state.txt"
mcuxpresso_run '' --stop-after 5
imports=$(grep -c -- "-import" "$MCUX_DIR/ide/calls.log") || true
if [[ $RC == 0 && $imports == 1 && ! -e $DIR/sudo-marker ]] &&
   grep -qF "[5] project sblib is in the workspace already" "$OUT" &&
   grep -qF "[5] project out8-bcu1 is in the workspace already" "$OUT"; then
    pass
else
    fail "rc $RC, $imports imports"
fi

start "mcuxpresso starter"
DIR="$MCUX_DONE"
OUT=""
printf 'export SB_TEST_ENV=mcuxpresso\n' > "$DIR/selfbus-env.sh"
RC2=0
"$DIR/workspace/mcuxpresso.sh" "a b" > "$DIR.starter.out" 2>&1 || RC2=$?
if [[ $RC2 == 0 ]] &&
   [[ "$(tail -n 2 "$MCUX_DIR/ide/calls.log")" == "-data $MCUX_WS a b"$'\n'"env SWT_GTK3=0 UBUNTU_MENUPROXY=0" ]]; then
    pass
else
    fail "starter $RC2"
fi

# A run after a finished step 5 names the IDE of the earlier run, or that it is gone
start "mcuxpresso again names the ide of the earlier run"
DIR="$MCUX_DONE"
OUT="$DIR.named.out"
mcuxpresso_run '' --stop-after 5
rc_named=$RC
named=$(grep -cF "[5] MCUXpresso IDE 25.6.136 in $MCUX_DIR (installed by this setup), workspace" "$OUT") || true
mv -- "$MCUX_DIR" "$MCUX_DIR.away"
OUT="$DIR.gone.out"
mcuxpresso_run '' --stop-after 5
mv -- "$MCUX_DIR.away" "$MCUX_DIR"
if [[ $rc_named == 0 && $named == 1 && $RC == 0 ]] && grep -qF "[5] done in an earlier run" "$OUT" &&
   grep -qF "[5] WARNING: the MCUXpresso IDE of the earlier run is gone ($MCUX_DIR/ide/mcuxpressoide)" "$OUT"; then
    pass
else
    fail "rc $rc_named and $RC, named $named times"
fi

# Changes of the developer stay: sblib/.cproject had one before the import, so it is not reset; the other files too
start "mcuxpresso workspace keeps changes of the developer"
mcuxpresso_prepare
mcuxpresso_download
MCUX_LIB="$DIR/repos/software-arm-lib"
printf '<!-- mine -->\n' >> "$MCUX_LIB/sblib/.cproject"
printf '<!-- mine -->\n' >> "$MCUX_LIB/logging/.project"
printf 'mine\n' > "$MCUX_LIB/notes.txt"
mcuxpresso_run 'y\n' --stop-after 5 --ide mcuxpresso
if [[ $RC == 0 ]] && grep -qF "<!-- mine -->" "$MCUX_LIB/sblib/.cproject" &&
   grep -qF "useByScannerDiscovery" "$MCUX_LIB/sblib/.cproject" &&
   grep -qF "<!-- mine -->" "$MCUX_LIB/logging/.project" && [[ -f $MCUX_LIB/notes.txt ]] &&
   git -C "$MCUX_LIB" diff --quiet -- vendor/CMSIS_CORE_LPC11xx/.cproject &&
   grep -qF "WARNING: sblib/.cproject has changes of your own; the setup does not reset it" "$OUT" &&
   ! grep -qF "reset the import change of sblib/.cproject" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "mcuxpresso failed import resets the rewrites"
mcuxpresso_prepare
mcuxpresso_download
SB_TEST_IDE_IMPORT_FAIL=1 mcuxpresso_run 'y\n' --stop-after 5 --ide mcuxpresso
if [[ $RC == 2 && -z "$(git -C "$DIR/repos/software-arm-lib" status --porcelain)" ]] &&
   grep -qF "ERROR: the import into $DIR/workspace/mcuxpresso-ws ended with the exit code 1, see setup.log" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# Step 7j with the IDE stub: steps 0 to 4 with --yes and the stub CMake (7a and 7b fail, the run ends with 5), then
# step 5 to 7 with --ide mcuxpresso
mcuxpresso_prepare_build() {
    setup_fake_cmake
    make_mcuxpresso_stubs
    MCUX_FILE="mcuxpressoide-25.6.136.x86_64.deb.bin"
    MCUX_DIR="$DIR/usr local/mcuxpressoide-25.6.136"
    mcuxpresso_download
}

start "build check 7j with mcuxpresso"
mcuxpresso_prepare_build
mcuxpresso_run 'y\n' --ide mcuxpresso
report="$DIR/setup-report.txt"
MCUX_LIB="$DIR/repos/software-arm-lib"
expected="-nosplash --launcher.suppressErrors -application org.eclipse.cdt.managedbuilder.core.headlessbuild"
expected+=" -data $DIR/workspace/mcuxpresso-ws -cleanBuild CMSIS_CORE_LPC11xx/Release"
# One headless run per build, the referenced projects of out8-bcu1 first (the stub IDE does not build them itself)
builds=$(grep -o -- "-cleanBuild .*" "$MCUX_DIR/ide/calls.log" | tr '\n' '|') || true
if [[ $RC == 5 ]] && grep -qF "7i  PASS" "$report" && grep -qF "7j  PASS" "$report" &&
   grep -qxF -- "$expected" "$MCUX_DIR/ide/calls.log" &&
   [[ $builds == "-cleanBuild CMSIS_CORE_LPC11xx/Release|-cleanBuild sblib/Release|$(
       printf '%s' "-cleanBuild out8-bcu1/Release o8 4t")|" ]] &&
   grep -qF "[7] (j) CMSIS_CORE_LPC11xx/Release: CMSIS_CORE_LPC11xx.axf " "$OUT" &&
   grep -qF "[7] (j) sblib/Release: sblib.axf " "$OUT" &&
   grep -qF "[7] (j) out8-bcu1/Release o8 4t: out8-bcu1.axf " "$OUT" &&
   grep -qF "[7] (j) git status of the library and the apps: no changes" "$OUT" &&
   grep -qF "[7] reset the build change of sblib/.cproject" "$OUT" &&
   grep -qF "[7] reset the build change of actuators/outputs/out8-bcu1/.cproject" "$OUT" &&
   [[ -f "$DIR/repos/software-arm-incubation/actuators/outputs/out8-bcu1/Release o8 4t/out8-bcu1.axf" ]] &&
   [[ -z "$(git -C "$MCUX_LIB" status --porcelain)" ]] &&
   [[ -z "$(git -C "$DIR/repos/software-arm-incubation" status --porcelain)" ]]; then
    pass
else
    fail "rc $RC, builds $builds"
fi
MCUX_BUILT="$DIR"

# A .cproject with changes of the developer before 7j is not reset: 7j fails and names it with the note that the IDE
# may have rewritten it too, in the apps and in the library, the others are reset; another changed file of the
# developer (sblib/.project) gets no note
start "build check 7j keeps a changed cproject of the developer"
DIR="$MCUX_BUILT"
OUT="$DIR.own.out"
printf '<!-- mine -->\n' >> "$DIR/repos/software-arm-incubation/actuators/outputs/out8-bcu1/.cproject"
printf '<!-- mine -->\n' >> "$DIR/repos/software-arm-lib/sblib/.cproject"
printf '<!-- mine -->\n' >> "$DIR/repos/software-arm-lib/sblib/.project"
mcuxpresso_run ''
note="(changed before the build; the IDE may have rewritten it too, check before you commit)"
if [[ $RC == 5 ]] && grep -qF "7j  FAIL" "$DIR/setup-report.txt" &&
   grep -qF "WARNING: actuators/outputs/out8-bcu1/.cproject has changes of your own; the setup does not reset" "$OUT" &&
   grep -qF "WARNING: sblib/.cproject has changes of your own; the setup does not reset" "$OUT" &&
   grep -qxF "[7] (j) FAIL: the repositories have changes after the build (git status --porcelain):" "$OUT" &&
   grep -qxF "[7] (j)   apps:  M actuators/outputs/out8-bcu1/.cproject $note" "$OUT" &&
   grep -qxF "[7] (j)   lib:   M sblib/.cproject $note" "$OUT" &&
   grep -qxF "[7] (j)   lib:   M sblib/.project" "$OUT" && [[ "$(grep -cF "$note" "$OUT")" == 2 ]] &&
   grep -qF "<!-- mine -->" "$DIR/repos/software-arm-incubation/actuators/outputs/out8-bcu1/.cproject" &&
   grep -qF "<!-- mine -->" "$DIR/repos/software-arm-lib/sblib/.cproject" &&
   [[ "$(git -C "$DIR/repos/software-arm-lib" status --porcelain)" == $' M sblib/.cproject\n M sblib/.project' ]]
then
    pass
else
    fail "rc $RC"
fi
"${GIT[@]}" -C "$DIR/repos/software-arm-incubation" checkout -q -- actuators/outputs/out8-bcu1/.cproject
"${GIT[@]}" -C "$DIR/repos/software-arm-lib" checkout -q -- sblib/.cproject sblib/.project

# Step 7 is not done after a FAIL, the next run repeats it; the .cproject rewrites are reset after a FAIL as well
start "build check 7j fails on build errors"
DIR="$MCUX_BUILT"
OUT="$DIR.errors.out"
SB_TEST_IDE_ERRORS=1 mcuxpresso_run ''
if [[ $RC == 5 ]] && grep -qF "7j  FAIL" "$DIR/setup-report.txt" &&
   grep -qF "[7] (j) FAIL: CMSIS_CORE_LPC11xx/Release ended with the exit code 1, 1 build results" "$OUT" &&
   grep -qF "[7] (j) FAIL: CMSIS_CORE_LPC11xx/Release: 2 errors, see setup.log" "$OUT" &&
   ! grep -qF "time limit" "$OUT" &&
   grep -qF "[7] reset the build change of sblib/.cproject" "$OUT" &&
   grep -qF "[7] reset the build change of actuators/outputs/out8-bcu1/.cproject" "$OUT" &&
   ! grep -qE '\(j\)   (lib|apps):' "$OUT" &&
   [[ -z "$(git -C "$DIR/repos/software-arm-lib" status --porcelain)" ]] &&
   [[ -z "$(git -C "$DIR/repos/software-arm-incubation" status --porcelain)" ]]; then
    pass
else
    fail "rc $RC"
fi

# Only the exit code 124 of timeout is the time limit
start "build check 7j names the time limit"
DIR="$MCUX_BUILT"
OUT="$DIR.timeout.out"
SB_TEST_IDE_EXIT=124 mcuxpresso_run ''
if [[ $RC == 5 ]] &&
   grep -qF "[7] (j) FAIL: CMSIS_CORE_LPC11xx/Release hit the time limit of 3600 s, 1 build results" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# "Build Failed" counts as FAIL, also with the exit code 0 and "0 errors"
start "build check 7j fails on build failed"
DIR="$MCUX_BUILT"
OUT="$DIR.failed.out"
SB_TEST_IDE_BUILD_FAILED=1 mcuxpresso_run ''
if [[ $RC == 5 ]] && grep -qF "7j  FAIL" "$DIR/setup-report.txt" &&
   grep -qF "[7] (j) FAIL: CMSIS_CORE_LPC11xx/Release: Build Failed, see setup.log" "$OUT" &&
   ! grep -qF "ended with" "$OUT" && ! grep -qF "(j) PASS" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# Only the IDE changed files: they are listed without the note on changes before the build
start "build check 7j fails on changes in the repositories"
DIR="$MCUX_BUILT"
OUT="$DIR.changes.out"
SB_TEST_IDE_CHANGES=1 mcuxpresso_run ''
if [[ $RC == 5 ]] && grep -qF "7j  FAIL" "$DIR/setup-report.txt" &&
   grep -qxF "[7] (j) FAIL: the repositories have changes after the build (git status --porcelain):" "$OUT" &&
   grep -qxF "[7] (j)   lib:   M sblib/.project" "$OUT" &&
   grep -qxF "[7] (j)   apps:  M actuators/outputs/out8-bcu1/.project" "$OUT" &&
   ! grep -qF "changed before the build" "$OUT" && ! grep -qF "(j) PASS" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# The report: the IDE part, the part "not in the folder" with the Debian package from dpkg -S and the hints
start "report names mcuxpresso and what is not in the folder"
DIR="$MCUX_BUILT"
OUT="$DIR.report.out"
mkdir -p -- "$DIR/home/mcuxpresso" "$DIR/home/.p2"
HOME="$DIR/home" mcuxpresso_run ''
report="$DIR/setup-report.txt"
if [[ $RC == 5 ]] && grep -qxF "Not in the folder:" "$report" &&
   grep -qxF "  Packages of NXP's installer: linkserver_25.6.131 mcu-link_installer_3.160 jlink" "$report" &&
   grep -qxF "    remove each one you do not need with: sudo dpkg -r <package>" "$report" &&
   grep -qxF "  The installer of NXP may also have installed libpython3.8 and dfu-util with apt" "$report" &&
   grep -qxF "  Folders of the IDE in your home folder: $DIR/home/mcuxpresso $DIR/home/.p2" "$report" &&
   grep -qxF "  $MCUX_DIR: MCUXpresso IDE, installed by this setup" "$report" &&
   grep -qxF "    Debian package mcuxpressoide-test, remove it with: sudo dpkg -r mcuxpressoide-test" "$report" &&
   grep -qxF "    NXP recommends a restart after the installation" "$report" &&
   grep -qxF "  MCUXpresso: MCUXpresso IDE 25.6.136 ($MCUX_DIR), installed by this setup" "$report" &&
   grep -qF "  Start:      $DIR/workspace/mcuxpresso.sh (loads selfbus-env.sh; SWT_GTK3=0" "$report" &&
   grep -qF "  Build:      7j builds CMSIS_CORE_LPC11xx/Release sblib/Release out8-bcu1/Release" "$report" &&
   grep -qxF "  libpython3.8: missing, the GDB of the IDE toolchain may not start" "$report" &&
   grep -qxF "  Debug:      not set up in the IDE (no LinkServer)" "$report" &&
   grep -qF "the IDE rewrites their .cproject files whenever it ends, also when you close its" "$report" &&
   grep -qF "window; do not commit that, reset it with git checkout -- '*.cproject'" "$report" &&
   grep -qF "  Restart the computer: NXP recommends it after the installation" "$report" &&
   grep -qF "  Start MCUXpresso: \"$DIR/workspace/mcuxpresso.sh\"" "$report"; then
    pass
else
    fail "rc $RC"
fi

# Without a package from dpkg -S the report says so; an IDE that was there before needs no restart
start "report without the package of mcuxpresso"
DIR="$MCUX_BUILT"
OUT="$DIR.report2.out"
sed -i -e 's/^mcuxpresso.package=.*/mcuxpresso.package=/' \
    -e 's/^mcuxpresso.installed=.*/mcuxpresso.installed=before this setup/' \
    -e 's/^mcuxpresso.companions=.*/mcuxpresso.companions=/' "$DIR/setup-state.txt"
HOME="$DIR/no home" mcuxpresso_run ''
report="$DIR/setup-report.txt"
if [[ $RC == 5 ]] && ! grep -qF "Packages of NXP's installer" "$report" &&
   ! grep -qF "Folders of the IDE in your home folder" "$report" &&
   grep -qxF "    Debian package unknown (dpkg -S $MCUX_DIR found none); remove it with: sudo dpkg -r <package>" \
       "$report" &&
   grep -qxF "  $MCUX_DIR: MCUXpresso IDE, installed before this setup" "$report" &&
   ! grep -qF "Restart the computer" "$report"; then
    pass
else
    fail "rc $RC"
fi

start "dry run plans the mcuxpresso build check"
run --dry-run --ide mcuxpresso
expect 0 "[7] plan: (j) MCUXpresso headless -cleanBuild CMSIS_CORE_LPC11xx/Release sblib/Release out8-bcu1/Release"

start "workspace in a dry run"
custom_args
run --yes --stop-after 4 "${CUSTOM[@]}"
OUT="$DIR.dry.out"
run --yes --dry-run --ide vscode
if [[ $RC == 0 && ! -e $DIR/workspace ]] &&
   grep -qF "[5] plan: write $DIR/workspace/code.sh, selfbus.code-workspace, .vscode/tasks.json" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# The OpenOCD configuration of the library for the LPC1115 (used by --probe-target lpc1115): CMSIS-DAP, SWD, the
# LPC11xx target, the clock after the target file (target/lpc1xxx.cfg sets 10 kHz), and no command that writes,
# programs or resets (comments do not count)
start "openocd configuration for the lpc1115"
cfg="$(dirname -- "$SETUP")/../../openocd/sbdap_lpc1115.cfg"
OUT=""
if [[ -f $cfg ]] && grep -qxF "source [find interface/cmsis-dap.cfg]" "$cfg" &&
   grep -qxF "transport select swd" "$cfg" && grep -qxF "adapter speed 1000" "$cfg" &&
   grep -qxF "source [find target/lpc11xx.cfg]" "$cfg" &&
   [[ "$(grep -xF -e "source [find target/lpc11xx.cfg]" -e "adapter speed 1000" "$cfg" | tail -n 1)" == \
      "adapter speed 1000" ]] &&
   ! grep -v '^[[:space:]]*#' "$cfg" | grep -qiwE "flash|program|reset|init|halt|mww|otp"; then
    pass
else
    fail "$cfg is missing or not as expected"
fi

# Debug: OpenOCD, udev rule
start "openocd download and udev rule"
custom_args
run --yes --stop-after 6 "${CUSTOM[@]}"
rules="$DIR/60-selfbus-debug.rules"
if [[ $RC == 0 && -x $DIR/tools/openocd-0.12.0-7/bin/openocd ]] &&
   [[ -f $DIR/downloads/xpack-openocd-0.12.0-7-linux-x64.tar.gz ]] &&
   grep -q '^hash.openocd=[0-9a-f]\{64\}$' "$DIR/setup-state.txt" &&
   grep -qF 'ATTRS{idVendor}=="2e8a", ATTRS{idProduct}=="000c"' "$rules" &&
   grep -qF 'ATTRS{idVendor}=="2e8a", ATTRS{idProduct}=="000f"' "$rules" &&
   grep -qxF "# SBDAP (CMSIS-DAP)" "$rules" &&
   grep -qF 'ATTRS{idVendor}=="1209", ATTRS{idProduct}=="da42", MODE="660", GROUP="plugdev"' "$rules" &&
   [[ "$(grep -c "^ATTRS{idVendor}" "$rules")" == 3 ]] &&
   grep -qF "udev rule not installed" "$OUT" &&
   grep -qF "step 7 checks it" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "openocd wrong hash"
custom_args
run --yes --stop-after 5 "${CUSTOM[@]}"
lib="$DIR/repos/software-arm-lib"
sed -i "s/^OPENOCD_LINUX_X86_64_SHA256=.*/OPENOCD_LINUX_X86_64_SHA256=$zeros/" "$lib/script/tool-pins.txt"
run --yes --stop-after 6
if [[ $RC == 2 && ! -e $DIR/tools/openocd-0.12.0-7 ]] &&
   [[ ! -e $DIR/downloads/xpack-openocd-0.12.0-7-linux-x64.tar.gz ]] && grep -qF "Nothing extracted" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "no-debug skips step 6"
custom_args
run --yes --stop-after 6 --no-debug "${CUSTOM[@]}"
if [[ $RC == 0 && ! -e $DIR/tools/openocd-0.12.0-7 && ! -e $DIR/60-selfbus-debug.rules ]] &&
   grep -qF "debug tools: skipped (--no-debug)" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

# Stubs for sudo, apt-get and udevadm (marker only); with the USB packages there is no package question
make_udev_stubs() {
    make_sudo_stubs
    cp -- "$DIR/stub bin/sudo" "$DIR/stub bin/udevadm"
}

start "udev declined"
custom_args
make_udev_stubs
PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" \
    run_input 'n\n' --stop-after 6 --ide none "${CUSTOM[@]}"
if [[ $RC == 0 && ! -e $DIR/sudo-marker && -f $DIR/60-selfbus-debug.rules ]] &&
   grep -qF "Install the udev rule" "$OUT" && grep -qF "sudo udevadm control --reload-rules" "$OUT" &&
   grep -q '^udev=not installed, to install: sudo install -m 0644 ' "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC or sudo was called"
fi

start "udev without an answer"
custom_args
make_udev_stubs
PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" \
    run --stop-after 6 "${CUSTOM[@]}"
if [[ $RC == 0 && ! -e $DIR/sudo-marker ]] && grep -qF "no answer, taken as no" "$OUT" &&
   grep -qF "udev rule not installed" "$OUT"; then
    pass
else
    fail "rc $RC or sudo was called"
fi

start "udev with yes and allow-sudo"
custom_args
make_udev_stubs
PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" \
    run --yes --allow-sudo --stop-after 6 "${CUSTOM[@]}"
if [[ $RC == 0 ]] && grep -qF "install -m 0644 -- $DIR/60-selfbus-debug.rules $(printf '%s' \
       "$SB_SETUP_FAKE_UDEV_RULES_DIR/60-selfbus-debug.rules")" "$DIR/sudo-marker" &&
   grep -qF "udevadm control --reload-rules" "$DIR/sudo-marker" &&
   grep -qx "udev=installed" "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

# The same rule installed and the user in plugdev and dialout (hooks, not this system): nothing to do, no sudo
start "udev rule already installed"
custom_args
SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" run --yes --stop-after 6 --ide none \
    "${CUSTOM[@]}"
mkdir -p -- "$DIR/rules.d"
cp -- "$DIR/60-selfbus-debug.rules" "$DIR/rules.d/"
sed -i '/^done=6$/d' "$DIR/setup-state.txt"
make_udev_stubs
OUT="$DIR.udev.out"
SB_SETUP_FAKE_UDEV_RULES_DIR="$DIR/rules.d" SB_SETUP_FAKE_GROUPS="users plugdev dialout" PATH="$DIR/stub bin:$PATH" \
    SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" run --stop-after 6
if [[ $RC == 0 && ! -e $DIR/sudo-marker ]] && grep -qF "[6] udev rule already installed" "$OUT" &&
   grep -qx "udev=installed" "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC or sudo was called"
fi

start "udev with yes without allow-sudo"
custom_args
make_udev_stubs
PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" \
    run --yes --stop-after 6 --ide none "${CUSTOM[@]}"
if [[ $RC == 0 && ! -e $DIR/sudo-marker && -f $DIR/60-selfbus-debug.rules ]] &&
   grep -qF "udev rule not installed" "$OUT" &&
   grep -q '^udev=not installed, to install: sudo install -m 0644 ' "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC or sudo was called"
fi

# Build check with RP2350 and debug tools, selfbus-env.sh, probe check
start "build check with rp and debug parts"
setup_fake_cmake
run --yes
lib="$DIR/repos/software-arm-lib"
if [[ $RC == 5 ]] && grep -qF "7d  FAIL" "$DIR/setup-report.txt" && grep -qF "7f  PASS" "$DIR/setup-report.txt" &&
   grep -qF "7g  WARN (not found" "$DIR/setup-report.txt" && grep -qF "7h  SKIP (no --probe-check)" "$DIR/setup-report.txt" &&
   grep -qF "(f) target/rp2350.cfg found" "$OUT" && grep -qF "(f) target/lpc11xx.cfg found" "$OUT" &&
   grep -qF "picotool: 2.2.0, commit" "$DIR/setup-report.txt" && [[ ! -e $lib/openocd-marker ]]; then
    pass
else
    fail "rc $RC"
fi
ENVDIR="$DIR"

start "selfbus-env.sh has the rp and debug variables"
DIR="$ENVDIR"
# shellcheck disable=SC2016
if bash -c 'source "$1/selfbus-env.sh" && [[ -d $PICO_SDK_PATH/.git && -f $PICOTOOL_DIR/picotoolConfig.cmake ]] &&
            [[ "$(command -v openocd)" == "$1/tools/openocd-0.12.0-7/bin/openocd" ]]' _ "$DIR"; then
    pass
else
    fail "$(cat "$DIR/selfbus-env.sh")"
fi

start "selfbus-env.sh puts arm gnu and picotool into PATH"
DIR="$ENVDIR"
# shellcheck disable=SC2016
if bash -c 'source "$1/selfbus-env.sh" && [[ :$PATH: == *":$ARM_TOOLCHAIN_PATH/bin:"* ]] &&
            [[ "$(command -v picotool)" == "$1/tools/picotool-2.2.0/bin/picotool" ]]' _ "$DIR"; then
    pass
else
    fail "$(cat "$DIR/selfbus-env.sh")"
fi

# The apps find the library next to them through SB_PATH_TO_SBLIB_REPO without the warning of the CMake fallback; the
# report names the layout
start "selfbus-env.sh and the report name the library next to the apps"
DIR="$ENVDIR"
# shellcheck disable=SC2016
if bash -c 'source "$1/selfbus-env.sh" && [[ $SB_PATH_TO_SBLIB_REPO == "$1/repos/software-arm-lib" ]]' _ "$DIR" &&
   grep -qxF "Layout:  library $DIR/repos/software-arm-lib next to the apps $DIR/repos/software-arm-incubation" \
       "$DIR/setup-report.txt"; then
    pass
else
    fail "$(cat "$DIR/selfbus-env.sh")"
fi

# Order in PATH: Ninja, a downloaded CMake (only that one), Arm GNU, picotool, OpenOCD, then the old PATH. The last
# case is the fallback "cmake" without a folder (no tool.cmake in the state): no "." in PATH.
for cmake_dir in /usr/bin tools/cmake-3.31.8/bin ""; do
    if [[ -n $cmake_dir ]]; then
        start "selfbus-env.sh path order with cmake in $cmake_dir"
    else
        start "selfbus-env.sh path order with cmake without a folder"
    fi
    RC=0
    (
        # shellcheck source=../selfbus-setup.sh
        source "$SETUP"
        SB_ROOT="$DIR"
        SB_LOG="$DIR/setup.log"
        SB_ENV_FILE="$DIR/selfbus-env.sh"
        SB_OPT[profile]=custom
        mkdir -p -- "$DIR/tools/picotool-2.2.0/bin"
        printf '#!/bin/sh\n' > "$DIR/tools/picotool-2.2.0/bin/picotool"
        chmod +x "$DIR/tools/picotool-2.2.0/bin/picotool"
        SB_STATE_VALUES[tool.picotool_dir]="$DIR/tools/picotool-2.2.0/lib/cmake/picotool"
        SB_STATE_VALUES[tool.openocd]="$DIR/tools/openocd-0.12.0-7"
        cmake=$cmake_dir/cmake
        if [[ -z $cmake_dir ]]; then
            cmake=cmake
        elif [[ $cmake_dir != /* ]]; then
            cmake=$DIR/$cmake
        fi
        write_env "$cmake" "$DIR/arm gnu" "$DIR/ninja"
    ) > "$OUT" 2>&1 || RC=$?
    expected="$DIR/ninja:$DIR/arm gnu/bin:$DIR/tools/picotool-2.2.0/bin:$DIR/tools/openocd-0.12.0-7/bin:/old path"
    if [[ -n $cmake_dir && $cmake_dir != /* ]]; then
        expected="$DIR/ninja:$DIR/$cmake_dir:${expected#"$DIR/ninja:"}"
    fi
    # shellcheck disable=SC2016
    path=$(bash -c 'PATH="/old path"; source "$1"; printf %s "$PATH"' _ "$DIR/selfbus-env.sh")
    if [[ $RC == 0 && $path == "$expected" && :$path: != *:.:* ]]; then
        pass
    else
        fail "rc $RC: $(cat "$DIR/selfbus-env.sh" 2>&1)"
    fi
done

start "build check with no-rp and no-debug"
setup_fake_cmake --no-rp --no-debug
run --yes
if [[ $RC == 5 ]] && grep -qF "7d  SKIP (--no-rp)" "$DIR/setup-report.txt" &&
   grep -qF "7f  SKIP (--no-debug)" "$DIR/setup-report.txt" && ! grep -qF "PICO_SDK_PATH" "$DIR/selfbus-env.sh" &&
   ! grep -qF "openocd" "$DIR/selfbus-env.sh" && [[ ! -e $DIR/tools/pico-sdk-2.2.0 ]]; then
    pass
else
    fail "rc $RC"
fi

start "probe check with a stub"
setup_fake_cmake
run --yes --probe-check
lib="$DIR/repos/software-arm-lib"
if [[ $RC == 5 ]] && grep -qF "7h  PASS (rp2350)" "$DIR/setup-report.txt" &&
   grep -qF -- "-f openocd/sbdap_pico2.cfg -c init -c targets -c shutdown" "$lib/openocd-marker" &&
   [[ "$(wc -l < "$lib/openocd-marker")" == 1 ]] && grep -qx "probe.target=rp2350" "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

start "probe check of the lpc1115 with a stub"
setup_fake_cmake
run --yes --probe-check --probe-target lpc1115
lib="$DIR/repos/software-arm-lib"
if [[ $RC == 5 ]] && grep -qF "7h  PASS (lpc1115)" "$DIR/setup-report.txt" &&
   grep -qF "(h) probe check of the lpc1115: openocd -f openocd/sbdap_lpc1115.cfg" "$DIR/setup.log" &&
   grep -qF -- "-f openocd/sbdap_lpc1115.cfg -c init -c targets -c shutdown" "$lib/openocd-marker" &&
   [[ "$(wc -l < "$lib/openocd-marker")" == 1 ]] && grep -qx "probe.target=lpc1115" "$DIR/setup-state.txt"; then
    pass
else
    fail "rc $RC"
fi

# A probe check again without --probe-target checks the target of the earlier one
start "probe check again takes the earlier target"
setup_fake_cmake
run --yes
printf 'done=7\n' >> "$DIR/setup-state.txt"
lib="$DIR/repos/software-arm-lib"
run --yes --probe-check --probe-target lpc1115
run --yes --probe-check
if [[ $RC == 0 ]] && grep -qF "(h) PASS (lpc1115)" "$OUT" &&
   [[ "$(grep -cF -- "-f openocd/sbdap_lpc1115.cfg -c init" "$lib/openocd-marker")" == 2 ]] &&
   ! grep -qF "sbdap_pico2.cfg" "$lib/openocd-marker" && grep -qx "probe.target=lpc1115" "$DIR/setup-state.txt"
then
    pass
else
    fail "rc $RC"
fi

start "probe check after a finished setup"
setup_fake_cmake
run --yes
printf 'done=7\n' >> "$DIR/setup-state.txt"
lib="$DIR/repos/software-arm-lib"
run --yes --probe-check
if [[ $RC == 0 ]] && grep -qF "(h) PASS" "$OUT" && grep -qF -- "-c init -c targets -c shutdown" "$lib/openocd-marker"
then
    pass
else
    fail "rc $RC"
fi

# The last lines: ~/.bashrc as a hint only, "log in again" only if this run added groups
start "final hints name bashrc and log in again"
setup_fake_cmake
make_udev_stubs
printf '#!/bin/sh\ncase $1 in -un) echo tester ;; -nG) echo users ;; esac\n' > "$DIR/stub bin/id"
chmod +x "$DIR/stub bin/id"
mkdir -p -- "$DIR/home"
HOME="$DIR/home" PATH="$DIR/stub bin:$PATH" run --yes --allow-sudo
bashrc="For every new shell add this line to ~/.bashrc: source \"$DIR/selfbus-env.sh\""
if [[ $RC == 5 ]] && grep -qF "usermod -aG plugdev,dialout tester" "$DIR/sudo-marker" &&
   grep -qF "$bashrc" "$DIR/setup-report.txt" &&
   grep -qF "Log in again: the groups plugdev,dialout were added in this run" "$DIR/setup-report.txt" &&
   [[ "$(tail -n 1 "$DIR/setup-report.txt")" == "  Log in again"* ]] &&
   grep -B 1 -x "Next:" "$DIR/setup-report.txt" | grep -qF "fix the FAIL items first"; then
    printf 'done=7\n' >> "$DIR/setup-state.txt"
    cp -- "$DIR/setup-report.txt" "$DIR/setup-report.before"
    OUT="$DIR.finished.out"
    HOME="$DIR/home" run --yes
    # A run again after PASS skips all steps: the last line says so, setup-report.txt stays the one of the earlier run
    finished="setup finished: all checks PASS (steps 0-7 from an earlier run, not checked again; run with --restart"
    finished+=" to check them again)"
    if [[ $RC == 0 ]] && grep -qxF "$finished" "$OUT" &&
       cmp -s -- "$DIR/setup-report.txt" "$DIR/setup-report.before" &&
       [[ "$(tail -n 1 "$OUT")" == "$bashrc" ]] && ! grep -qF "Log in again" "$OUT" &&
       [[ ! -e $DIR/home/.bashrc ]]; then
        pass
    else
        fail "rc $RC at the end of the setup"
    fi
else
    fail "rc $RC or setup-report.txt without the hints"
fi

# A finished run in which 6b adds the groups: "log in again" is the last line on the console (7 done earlier)
start "final hints log in again on the console"
setup_fake_cmake
run --yes --stop-after 5
make_udev_stubs
printf '#!/bin/sh\ncase $1 in -un) echo tester ;; -nG) echo users ;; esac\n' > "$DIR/stub bin/id"
chmod +x "$DIR/stub bin/id"
printf 'done=7\n' >> "$DIR/setup-state.txt"
PATH="$DIR/stub bin:$PATH" SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" run --yes --allow-sudo
# A run that continues: only the steps of the earlier run are named in the last line (step 6 ran now)
finished="setup finished: all checks PASS (steps 0-5, 7 from an earlier run, not checked again; run with --restart"
finished+=" to check them again)"
if [[ $RC == 0 ]] && grep -qF "usermod -aG plugdev,dialout tester" "$DIR/sudo-marker" &&
   grep -qxF "$finished" "$OUT" &&
   [[ "$(tail -n 1 "$OUT")" == "Log in again: the groups plugdev,dialout were added in this run" ]]; then
    pass
else
    fail "rc $RC"
fi

# Step 7 (i) and the IDE part of the report
start "build check with vscode"
SB_SETUP_FAKE_INSTALLED_PKGS="$SB_SETUP_FAKE_INSTALLED_PKGS $USB_PKGS" setup_fake_cmake
# compile_commands.json as the RP2350 build of out8-bcu1 in step 7 leaves it (the stub cmake builds nothing)
build="$DIR/repos/software-arm-incubation/actuators/outputs/out8-bcu1/cmake-build/rp2350-pico2"
mkdir -p -- "$build"
printf '[]\n' > "$build/compile_commands.json"
run --yes --ide vscode
report="$DIR/setup-report.txt"
commit=$(printf 'c%.0s' {1..40})
if [[ $RC == 5 ]] && grep -qF "7i  PASS" "$report" && grep -qF "(i) workspace files are valid JSON" "$OUT" &&
   grep -qF "(i) VS Code 1.99.0, commit $commit" "$OUT" &&
   grep -qF "  VS Code:    1.99.0, commit $commit, portable mode, settings and extensions in data/" "$report" &&
   grep -qF "  Extensions: test.dep@1.0.0, test.main@2.0.0" "$report" &&
   grep -qF "              no other extensions are needed; recommendations are off" "$report" &&
   grep -qF "  Space:      about 1.5 GB in tools/ with the extensions" "$report" &&
   grep -qF "  Start:      $DIR/workspace/code.sh (loads selfbus-env.sh)" "$report" &&
   grep -qF "  Workspace:  $DIR/workspace/selfbus.code-workspace" "$report" &&
   grep -qF "  First start: confirm \"Trust\" for the folders of the workspace" "$report" &&
   grep -qF "  Build:      \"CMake: Select Configure Preset\" once in each project" "$report" &&
   grep -qF 'Flash:      tasks "RP2350: flash over USB (BOOTSEL, picotool load -x)" and "RP2350: flash' "$report" &&
   grep -qF '(Cortex-Debug, OpenOCD)": manual, needs the board' "$report" &&
   grep -qF "  LPC11xx debugging: not in the workspace yet" "$report" &&
   grep -qF "  Start VS Code: \"$DIR/workspace/code.sh\"" "$report"
then
    pass
else
    fail "rc $RC"
fi

# picotool without USB (the fixtures have no libusb): no BOOTSEL task, the report names the probe
start "vscode without a bootsel task when picotool has no usb"
setup_fake_cmake
run --yes --ide vscode
report="$DIR/setup-report.txt"
tasks="$DIR/workspace/.vscode/tasks.json"
if [[ $RC == 5 ]] && grep -qx "picotool.usb=no" "$DIR/setup-state.txt" && json_valid "$tasks" &&
   ! grep -qF "bin/picotool" "$tasks" && ! grep -qF '"load"' "$tasks" &&
   grep -qF '"label": "RP2350: flash over the probe (OpenOCD program)"' "$tasks" &&
   grep -qxF "            no USB: flash over the debug probe" "$report" &&
   grep -qF '  Flash:      tasks "RP2350: flash over the probe (OpenOCD program)", for the launch' "$report" &&
   grep -qF "no BOOTSEL task: picotool has no USB, flash over the probe" "$report" && ! grep -qF "BOOTSEL, picotool" \
       "$report"; then
    pass
else
    fail "rc $RC"
fi

# Without USB and without OpenOCD there is no flash task: one line, no hint to flash over a probe
start "report without a flash task"
setup_fake_cmake --no-debug
run --yes --ide vscode
report="$DIR/setup-report.txt"
if [[ $RC == 5 ]] && grep -qF '"tasks": []' "$DIR/workspace/.vscode/tasks.json" &&
   grep -qF "  Flash:      no task (picotool without USB, no OpenOCD with --no-debug)" "$report" &&
   ! grep -qF -e "flash over the probe" -e "flash over the debug probe" "$report" &&
   grep -qF "  Debug:      not set up (--no-debug)" "$report"; then
    pass
else
    fail "rc $RC"
fi

# An existing settings.json of the developer (with a comment) stays as it is; step 5 and the report name the keys of the
# setup it lacks
start "report names keys missing in an existing settings.json"
setup_fake_cmake
run --yes --ide vscode --stop-after 5
settings="$DIR/tools/vscode-1.99.0/data/user-data/User/settings.json"
printf '{\n    // mine\n    "update.mode": "none",\n    "chat.disableAIFeatures": true\n}\n' > "$settings"
cp -- "$settings" "$DIR/settings.json.before"
sed -i '/^done=5$/d' "$DIR/setup-state.txt"
run --yes
report="$DIR/setup-report.txt"
lacks="extensions.autoUpdate, extensions.autoCheckUpdates, extensions.ignoreRecommendations, telemetry.telemetryLevel"
lacks+=", cmake.enableAutomaticKitScan, C_Cpp.intelliSenseCachePath, C_Cpp.default.browse.databaseFilename"
if [[ $RC == 5 ]] && cmp -s -- "$settings" "$DIR/settings.json.before" &&
   grep -qF "[5] WARNING: the existing $settings lacks $lacks; delete it" "$OUT" &&
   grep -qF "  Settings:   $settings existed before the setup and lacks $lacks;" "$report" &&
   grep -qF "              delete it and run the setup again with --restart to get them" "$report"; then
    pass
else
    fail "rc $RC"
fi

start "build check with clion"
setup_fake_cmake
run --yes --ide clion
report="$DIR/setup-report.txt"
if [[ $RC == 5 ]] && grep -qF "7i  PASS" "$report" && grep -qF "(i) CLion 9.9.9" "$OUT" &&
   grep -qF "  CLion:      CLion 9.9.9 ($DIR/tools/clion-9.9.9)" "$report" &&
   grep -qF "  License:    your own JetBrains license" "$report" &&
   grep -qF "  First start: confirm \"Trust Project\" when CLion opens a project" "$report" &&
   grep -qF "  Space:      about 5.8 GB in tools/" "$report" &&
   grep -qF "  Start:      $DIR/workspace/clion.sh (loads selfbus-env.sh" "$report" &&
   grep -qF "  Projects:   open a folder with CMakePresets.json" "$report" &&
   grep -qF "  LPC11xx debugging: not in the workspace yet" "$report" &&
   grep -qF "  Start CLion: \"$DIR/workspace/clion.sh\"" "$report"
then
    pass
else
    fail "rc $RC"
fi

# --ide none: no IDE, no workspace, no hint to start one, as before the IDE step
start "build check with ide none"
setup_fake_cmake
run --yes --ide none
report="$DIR/setup-report.txt"
if [[ $RC == 5 && ! -e $DIR/workspace ]] && ! compgen -G "$DIR/tools/vscode-*" > /dev/null &&
   ! compgen -G "$DIR/tools/clion-*" > /dev/null && ! compgen -G "$DIR/downloads/*.vsix" > /dev/null &&
   grep -qF "7i  SKIP (--ide none)" "$report" && grep -A 1 -x "IDE:" "$report" | grep -qx "  none (--ide none)" &&
   grep -qF "7j  SKIP (no --ide mcuxpresso)" "$report" && ! grep -qF "Not in the folder" "$report" &&
   ! grep -qF "Start VS Code" "$report" && ! grep -qF "Start CLion" "$report"; then
    pass
else
    fail "rc $RC"
fi

# Each case: a change after step 5, the FAIL line expected from (i)
while IFS='|' read -r what change error; do
    start "build check finds $what"
    setup_fake_cmake
    run --yes --ide vscode --stop-after 5
    code="$DIR/tools/vscode-1.99.0"
    pins="$DIR/repos/software-arm-lib/script/tool-pins.txt"
    case $change in
        extension) sed -i '/^test.main@/d' "$code/data/extensions.txt" ;;
        json) printf '{"version": "0.2.0",}\n' > "$DIR/workspace/.vscode/launch.json" ;;
        file) rm -f -- "$DIR/workspace/code.sh" ;;
        version) sed -i 's/^VSCODE_VERSION=.*/VSCODE_VERSION=1.99.1/' "$pins" ;;
        start) printf '#!/bin/sh\nexit 1\n' > "$code/bin/code" ;;
    esac
    OUT="$DIR.step7.out"
    run --yes
    if [[ $RC == 5 ]] && grep -qF "7i  FAIL" "$DIR/setup-report.txt" && grep -qF "$error" "$OUT"; then
        pass
    else
        fail "rc $RC"
    fi
done <<'EOF'
a missing extension|extension|(i) FAIL: extension test.main@2.0.0 is not installed
invalid workspace json|json|(i) FAIL: not valid JSON:
a missing starter|file|/workspace/code.sh missing
another vs code version|version|pinned are 1.99.1 and cccc
a vs code that does not start|start|(i) FAIL: VS Code in
no compile_commands.json of the build check|none|rp2350-pico2/compile_commands.json missing, the code completion
EOF

start "dry run plans the ide check"
run --yes --dry-run
expect 0 "[7] plan: (i) vscode --version, the pinned extensions of VS Code and the files in workspace/"

start "dry run plans the clion check without extensions"
run --yes --dry-run --ide clion
if [[ $RC == 0 ]] && grep -qF "[7] plan: (i) clion --version and the files in workspace/" "$OUT" &&
   ! grep -qF "extensions of VS Code" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "dry run without an ide plans no ide check"
run --yes --dry-run --ide none
if [[ $RC == 0 ]] && grep -qF "[7] plan: write" "$OUT" && ! grep -qF "plan: (i)" "$OUT"; then
    pass
else
    fail "rc $RC"
fi

start "probe check needs the debug tools"
run --yes --dry-run --probe-check --no-debug
expect 2 "--probe-check needs the debug tools"

start "probe target needs the probe check"
run --yes --dry-run --probe-target lpc1115
expect 2 "--probe-target is only used with --probe-check"

start "unknown probe target"
run --yes --dry-run --probe-check --probe-target lpc1768
expect 2 "unknown probe target 'lpc1768', choose one of: rp2350 lpc1115"

start "dry run plans the probe check of the target"
run --yes --dry-run --probe-check --probe-target lpc1115
expect 0 "plan: (h) probe check of the lpc1115, openocd -f openocd/sbdap_lpc1115.cfg -c init -c targets -c shutdown"

# Removes <path> if it is there (rm does not follow links); a program of a test may still hold a file for a while, so
# it tries REMOVE_ATTEMPTS times a second apart and then writes a warning. Fails if <path> is still there.
remove_created() {
    local attempt
    for ((attempt = 1; attempt <= REMOVE_ATTEMPTS; attempt++)); do
        rm -rf -- "$1" 2> /dev/null || true
        if [[ ! -e $1 && ! -L $1 ]]; then
            return 0
        fi
        sleep 1
    done
    printf 'warning: could not remove %s\n' "$1"
    return 1
}

# Clean up: only what the run created, and only after a run without a failed test and without --keep
printf '\n'
if ((KEEP == 1)); then
    printf 'kept the work folder %s (--keep)\n' "$WORK"
elif ((FAILED > 0)); then
    printf '%s\n' "${FAILED_KEPT[@]}" | sort -u
    printf 'kept the work folder %s\n' "$WORK"
else
    removed=1
    for name in "${CREATED[@]}"; do
        remove_created "$WORK/$name" || removed=0
    done
    for dir in "${CASE_DIRS[@]}"; do
        for path in "$dir" "$dir".out "$dir".*.out; do
            if [[ -n ${OUT_BEFORE[$path]:-} ]]; then
                printf 'kept %s (there before the run)\n' "$path"
            else
                remove_created "$path" || removed=0
            fi
        done
    done
    for path in "${BEFORE[@]}"; do
        printf 'kept %s (there before the run)\n' "$path"
    done
    if ((WORK_CREATED == 1)) && [[ -z "$(ls -A -- "$WORK")" ]]; then
        rmdir -- "$WORK" || removed=0
    fi
    if ((WORK_CREATED == 1)) && [[ -d $WORK ]]; then
        printf 'kept the work folder %s (not empty)\n' "$WORK"
    elif ((removed == 1)); then
        printf 'removed what the tests created in %s\n' "$WORK"
    fi
fi
printf '\n%d passed, %d failed, %d skipped\n' "$PASSED" "$FAILED" "$SKIPPED"
((FAILED == 0))
