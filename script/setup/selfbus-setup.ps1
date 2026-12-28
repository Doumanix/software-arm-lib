#Requires -Version 7.4
# Guided setup of the Selfbus build environment for the LPC11xx and the RP2350 on Windows (Windows 11 x64).
#
# Put this file and selfbus-setup.cmd into an empty folder and start the starter there: selfbus-setup.cmd [options]
# (it gets PowerShell 7 when there is none; pwsh -File selfbus-setup.ps1 [options] works as well).
# Everything is written below that folder:
#   repos\software-arm-incubation\     apps on the branch of the profile
#   repos\software-arm-lib\            the library on the branch of the profile, next to the apps (no submodule)
#   tools\pwsh-<version>\              PowerShell 7, only if there is no pwsh 7.6 or newer (by selfbus-setup.cmd)
#   tools\git-<version>\               MinGit, only if there is no git in PATH
#   tools\cmake-<version>\             only if the CMake in PATH is older than 3.28
#   tools\arm-gnu-toolchain-<version>\ Arm GNU Toolchain (with GDB)
#   tools\ninja-<version>\             Ninja
#   tools\pico-sdk-<version>\          Pico SDK at the pinned tag and commit, without submodules (not with --no-rp)
#   tools\picotool-<version>\picotool\ picotool, the Windows build of raspberrypi/pico-sdk-tools (not with --no-rp)
#   tools\openocd-<version>\           xPack OpenOCD for CMSIS-DAP probes, RP2350 and LPC11xx (not with --no-debug)
#   tools\vscode-<version>\            VS Code in portable mode with the pinned extensions in data\ (--ide vscode)
#   tools\clion-<version>\             CLion, the license is up to the developer (--ide clion)
#   workspace\                         starter code.cmd, clion.cmd or mcuxpresso.cmd that loads selfbus-env.cmd; for
#                                      VS Code also selfbus.code-workspace and .vscode\ with the flash tasks and the
#                                      debug setup; for MCUXpresso its workspace mcuxpresso-ws\
#   downloads\                         downloads, each checked with its SHA-256 before it is extracted (the MCUXpresso
#                                      installer: download it yourself, see --ide mcuxpresso)
#   selfbus-env.ps1, selfbus-env.cmd   set ARM_TOOLCHAIN_PATH, PICO_SDK_PATH, PICOTOOL_DIR, SB_PATH_TO_SBLIB_REPO and
#                                      PATH, for PowerShell (dot-source it) and cmd.exe
#   setup-state.txt, setup.log, setup-report.txt
# Nothing is installed into the system: no registry, no user environment variables. Only with --ide mcuxpresso and
# after asking, the installer of NXP runs with administrator rights (UAC): the IDE goes to
# C:\nxp\MCUXpressoIDE_<version>\, not into the folder; you accept its license in the installer.
# Versions, URLs and SHA-256 of the Arm GNU Toolchain, Ninja, CMake, picotool, OpenOCD, VS Code with its extensions
# and CLion and the commit of the Pico SDK are pinned in script/tool-pins.txt of the library, the MCUXpresso installer
# with its file name, size and SHA-256; the MinGit pin below is a copy of MINGIT_* there (step 3 runs before the
# library is cloned). The debug probe is only looked for (WinUSB or HID), no driver is installed.
#
# Steps: 0 checks, 1 profile, 2 system packages (not needed on Windows), 3 repositories, 4 tools (CMake, Arm GNU
# Toolchain, Ninja, Pico SDK, picotool), 5 IDE (VS Code, CLion or MCUXpresso with --ide, workspace\), 6 debug tools
# (6a OpenOCD, 6b USB access, 6c GDB), 7 build check and report (LPC11xx, RP2350, OpenOCD, GDB, IDE, MCUXpresso build;
# a probe only with --probe-check). An interrupted run continues at the first open step.
#
# Test hooks (only for script/setup/test/, not for normal use):
#   SB_SETUP_FAKE_WINDOWS_BUILD=<n>         build number of Windows
#   SB_SETUP_ARCH=<arch>                    architecture of Windows (X64, Arm64, ...)
#   SB_SETUP_FAKE_FREE_KB=<n>               free space in KiB
#   SB_SETUP_FAKE_NET=ok|fail               result of the network check
#   SB_SETUP_FAKE_LONG_PATHS=0|1            LongPathsEnabled of Windows
#   SB_SETUP_FAKE_CMAKE_VERSION=<v>|none    version of the CMake in PATH
#   SB_SETUP_FAKE_GIT_IN_PATH=none          take no git from PATH
#   SB_SETUP_FAKE_HOST_COMPILER=none        no host compiler in PATH
#   SB_SETUP_FAKE_GIT_BASE_URL=<url>        download MinGit from here (file:// works), the SHA-256 is checked
#                                           anyway
#   SB_SETUP_FAKE_CMAKE_BASE_URL=<url>      the same for CMake
#   SB_SETUP_FAKE_ARM_GNU_BASE_URL=<url>    the same for the Arm GNU Toolchain
#   SB_SETUP_FAKE_NINJA_BASE_URL=<url>      the same for Ninja
#   SB_SETUP_FAKE_PICOTOOL_BASE_URL=<url>   the same for picotool
#   SB_SETUP_FAKE_PICO_SDK_GIT_URL=<url>    clone the Pico SDK from here (local path works), the commit is checked
#                                           anyway
#   SB_SETUP_FAKE_OPENOCD_BASE_URL=<url>    download OpenOCD from here (file:// works), the SHA-256 is checked anyway
#   SB_SETUP_FAKE_VSCODE_BASE_URL=<url>     the same for VS Code
#   SB_SETUP_FAKE_VSCODE_EXT_BASE_URL=<url> the same for all VSIX files of the VS Code extensions
#   SB_SETUP_FAKE_CLION_BASE_URL=<url>      the same for CLion
#   SB_SETUP_FAKE_CLION_PROGRAM=<file>      run this stub instead of bin\clion.bat in tools\clion-<version>\
#   SB_SETUP_FAKE_CLION_TIMEOUT=<s>         time limit of clion.bat --version in check 7i in seconds
#   SB_SETUP_FAKE_USB_DEVICES=<file>|none   USB devices instead of those of Windows, one per line: <instance ID>
#                                           <service>
#   SB_SETUP_FAKE_OPENOCD_PROGRAM=<file>    run this stub instead of bin\openocd.exe in tools\openocd-<version>\
#   SB_SETUP_FAKE_GDB_PROGRAM=<file>        run this stub instead of arm-none-eabi-gdb.exe of the Arm GNU Toolchain
#   SB_SETUP_FAKE_MCUXPRESSO_BASE=<dir>     instead of C:\nxp, the folder of the MCUXpresso IDE installations
#   SB_SETUP_FAKE_MCUXPRESSO_FREE_KB=<n>    free space in KiB on the drive of that folder
#   SB_SETUP_FAKE_MCUXPRESSO_PROGRAM=<file> run this stub instead of ide\mcuxpressoidec.exe of the MCUXpresso IDE
#   SB_SETUP_FAKE_MCUXPRESSO_TIMEOUT=<s>    time limit of each headless run of the MCUXpresso IDE in seconds
#   SB_SETUP_FAKE_RUNAS=<file>              run this stub with the checked installer as argument instead of the
#                                           installer with administrator rights
#   SB_SETUP_FAKE_KEY=1                     in a console of its own the script does not wait for a key at the end
#   SB_SETUP_FAKE_DOWNLOAD_TIMEOUT=<s>      seconds without download progress and for a connection attempt
#                                           instead of 60 and 30

Set-StrictMode -Version 3.0
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

# Profiles: library and apps repository with branch. The library is cloned next to the apps as
# repos\software-arm-lib, the apps use no submodule.
$SbForksBranch = 'RP235x-compatibility'
$SbProfiles = @('forks', 'selfbus', 'darthyson', 'custom')
$SbDefaultProfile = 'forks'
# IDE of step 5; MCUXpresso is installed half-automatically (download with an NXP account, administrator rights,
# license), so not with --yes
$SbIdes = @('none', 'vscode', 'clion', 'mcuxpresso')
$SbDefaultIde = 'vscode'
$SbProfileLibUrl = @{
    forks     = 'https://github.com/Doumanix/software-arm-lib.git'
    selfbus   = 'https://github.com/selfbus/software-arm-lib.git'
    darthyson = 'https://github.com/Darthyson/software-arm-lib.git'
}
$SbProfileLibBranch = @{ forks = $SbForksBranch; selfbus = 'main'; darthyson = 'dev/lib-refactor' }
$SbProfileAppsUrl = @{
    forks     = 'https://github.com/Doumanix/software-arm-incubation.git'
    selfbus   = 'https://github.com/selfbus/software-arm-incubation.git'
    darthyson = 'https://github.com/Darthyson/software-arm-incubation.git'
}
$SbProfileAppsBranch = @{ forks = $SbForksBranch; selfbus = 'main'; darthyson = 'dev/apps-lib-refactor' }
$SbProfileText = [ordered]@{
    forks     = 'public forks with the CMake build (recommended)'
    selfbus   = 'Selfbus upstream main (submodule layout: IDE and CMake miss the library, to look at only)'
    darthyson = 'Darthyson dev/*lib-refactor (submodule layout: IDE and CMake miss the library, to look at only)'
    custom    = 'own URLs and branches (--lib-url, --lib-branch, --apps-url, --apps-branch)'
}

# MinGit for step 3, a copy of MINGIT_* in script/tool-pins.txt; change both together
$SbGitPin = @{
    VERSION  = '2.56.1.windows.2'
    BASE_URL = 'https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.2'
    FILE     = 'MinGit-2.56.1.2-64-bit.zip'
    SHA256   = 'e9a9cad9be796c049d2bf709aadb728d85615011675b8e0c67548bda66f30d28'
}

# Fixed time stamp for the build check, so that the image hashes can be compared (2025-01-01 00:00:00 UTC)
$SbSourceDateEpoch = '1735689600'
$SbMinCmake = '3.28'
# Free space in GB by IDE: below the minimum the setup stops, below the warning it only warns. Measured on Windows 11:
# a run without an IDE takes about 2.8 GB with the RP2350 part and the debug tools (tools 1.7 GB, downloads 0.5 GB,
# repositories with the builds 0.7 GB), 4.3 GB with VS Code (1.4 GB with its extensions, its 0.4 GB archive until it
# is extracted) and 9.5 GB with CLion (6.7 GB extracted, its 2.4 GB archive until it is extracted). MCUXpresso: the
# folder as without an IDE plus 1.1 GB for the installer in downloads\ and its workspace; the IDE itself goes to
# C:\nxp, which needs SbMcuxMinFreeGb GB (measured: 2.3 GB for the IDE, 0.1 GB for LinkServer and LPCScrypt).
$SbMinFreeGb = @{ none = 4; vscode = 6; clion = 14; mcuxpresso = 6 }
$SbWarnFreeGb = @{ none = 10; vscode = 12; clion = 20; mcuxpresso = 12 }
$SbSetupSize = @{
    none = 'about 2.8 GB'; vscode = 'about 4.3 GB with VS Code'; clion = 'about 9.5 GB with CLion'
    mcuxpresso = 'about 4 GB with the MCUXpresso installer'
}
$SbIdeWith = @{ none = 'without an IDE'; vscode = 'with VS Code'; clion = 'with CLion'; mcuxpresso = 'with MCUXpresso' }
$SbMcuxMinFreeGb = 4
# Page of the MCUXpresso IDE at NXP, its downloads need an NXP account
$SbMcuxPage = 'https://www.nxp.com/mcuxpresso/ide'
# Time limits of a headless run of the IDE in seconds: the import, and one build in step 7j
$SbMcuxImportTimeout = 900
$SbMcuxBuildTimeout = 3600
# Builds of step 7j, <project>/<configuration> of -cleanBuild, one headless run each in this order. -cleanBuild does
# not build the referenced projects: "Release o8 4t" of out8-bcu1 links -lCMSIS_CORE_LPC11xx -lsblib from
# ${workspace_loc:/CMSIS_CORE_LPC11xx/Release} and ${workspace_loc:/sblib/Release} (its .cproject), so these two come
# first; it needs no logger. One run per build names the build that fails.
$SbMcuxBuilds = @('CMSIS_CORE_LPC11xx/Release', 'sblib/Release', 'out8-bcu1/Release o8 4t')
# Time limit of <ide> --version in check 7i in seconds
$SbVersionTimeout = 120
# Exit code of a program that Ctrl+C ended (STATUS_CONTROL_C_EXIT, 0xC000013A); the script then ends with 130 as on
# Linux (128 + SIGINT)
$SbCtrlCExit = -1073741510
# Space of the IDEs in tools\, for the report
$SbVscodeSpace = 'about 1.4 GB'
$SbClionSpace = 'about 6.7 GB'
# Where CLion keeps its settings, caches and logs (clion.bat, dataDirectoryName in product-info.json); --version
# writes nothing there. The setup leaves that to CLion.
$SbClionProfile = ('CLion writes its settings, caches and logs to %APPDATA%\JetBrains and %LOCALAPPDATA%\JetBrains ' +
                   'when it runs (not into the setup folder)')
# Windows 11 starts with build 22000
$SbMinWindowsBuild = 22000
# The longest path of a build is the dependency file (.obj.d) of an object of out8-bcu1 in Release: 220 characters
# plus the folder path twice (CMake puts the full path of a source outside the project below CMakeFiles).
# arm-none-eabi-gcc fails at 260 characters (MAX_PATH with its terminating null) also with LongPathsEnabled=1, so a
# longer folder path may break the build whatever the setting is.
$SbMaxPath = 259
$SbBuildPathPart = 220
$SbLongFolderPath = [math]::Floor(($SbMaxPath - $SbBuildPathPart) / 2)
$SbSteps = @('0', '1', '2', '3', '4', '5', '6', '7')
# CMSIS-DAP probes of step 6 (v2 over WinUSB or v1 over HID; vendor:product as the probe reports it): SBDAP
# (VID 0x1209 of pid.codes, PID 0xda42) and the Raspberry Pi Debug Probe (raspberrypi/debugprobe, src/usb_descriptors.c)
$SbProbes = @(
    [pscustomobject]@{ Name = 'SBDAP'; Id = '1209:da42' }
    [pscustomobject]@{ Name = 'Raspberry Pi Debug Probe'; Id = '2e8a:000c' }
)

$SbRoot = $PSScriptRoot
$SbStartDir = (Get-Location).ProviderPath
$SbLog = Join-Path $SbRoot 'setup.log'
$SbState = Join-Path $SbRoot 'setup-state.txt'
$SbEnvPs1 = Join-Path $SbRoot 'selfbus-env.ps1'
$SbEnvCmd = Join-Path $SbRoot 'selfbus-env.cmd'
$SbReport = Join-Path $SbRoot 'setup-report.txt'
$SbAppsDir = Join-Path $SbRoot 'repos\software-arm-incubation'
$SbToolsDir = Join-Path $SbRoot 'tools'
$SbDownloads = Join-Path $SbRoot 'downloads'
$SbSystem32 = Join-Path $env:SystemRoot 'System32'
$SbCurl = Join-Path $SbSystem32 'curl.exe'
$SbUtf8 = [System.Text.UTF8Encoding]::new($false)

# Options and state
$SbYes = $false
$SbDryRun = $false
$SbProbeCheck = $false
# Target of the probe check (--probe-target); empty: the target of the earlier check in the state, else rp2350
$SbProbeTarget = ''
$SbProbeTargets = @('rp2350', 'lpc1115')
# OpenOCD configuration of the library in openocd/ for each target of the probe check
$SbProbeCfg = @{ rp2350 = 'sbdap_pico2.cfg'; lpc1115 = 'sbdap_lpc1115.cfg' }
$SbRestart = $false
$SbResume = $false
$SbStopAfter = ''
$SbOpt = [ordered]@{
    profile = ''; lib_url = ''; lib_branch = ''; apps_url = ''; apps_branch = ''; with_host_tests = '0'
    force_distro = '0'; no_download = '0'; no_rp = '0'; no_debug = '0'; ide = ''
}
$SbCli = @{}
$SbStateValues = [ordered]@{}
$SbResult = @{}
$SbPin = @{}
$SbDone = [System.Collections.Generic.List[string]]::new()
# Steps that this run skipped because an earlier run had done them; they are not checked again
$SbSkipped = [System.Collections.Generic.List[string]]::new()
$SbStep = '-'
$SbAnswer = ''
$SbAnswerEof = $false
$SbEnded = $false
# git of step 3
$SbGit = ''
# Exit code of the program that Get-SbFirstLine ran last
$SbFirstLineCode = 0
# Output lines of the program that Invoke-SbTimed ran last
$SbTimedLines = [System.Collections.Generic.List[string]]::new()
# .cproject files of the MCUXpresso workspace without changes before a headless run, and those with changes of the
# developer (Save-SbMcuxClean)
$SbMcuxClean = [System.Collections.Generic.List[string]]::new()
$SbMcuxOwn = [System.Collections.Generic.List[string]]::new()

function Show-SbUsage {
    @'
Usage: selfbus-setup.cmd [options]

Sets up the Selfbus build environment for the LPC11xx and the RP2350 in the folder of this script (Windows 11
x64).

  --profile <name>       forks (default), selfbus, darthyson or custom
  --lib-url <url>        library repository for the profile custom (URL, file:// or local path)
  --lib-branch <branch>  library branch for the profile custom
  --apps-url <url>       apps repository for the profile custom
  --apps-branch <branch> apps branch for the profile custom
  --yes                  no questions, take the recommended answers
  --allow-sudo           no effect on Windows: nothing is installed into the system
  --force-distro         continue on a Windows version that is not tested (Windows 10)
  --with-host-tests      also build and run the host tests of the library (needs a host compiler in PATH)
  --no-download          the build check downloads nothing (-DSB_NO_DOWNLOAD=ON for build-lpc.cmake)
  --no-rp                only the LPC11xx: no Pico SDK, no picotool, no RP2350 build check
  --no-debug             no debug tools: no OpenOCD, no USB check, no GDB check
  --ide <name>           IDE of step 5: vscode (default, also with --yes), clion, mcuxpresso (not with --yes) or
                         none
  --probe-check          with a plugged in probe and target: OpenOCD only connects and reads (init, targets,
                         shutdown); no flash, no reset. Without this option the setup touches no hardware.
  --probe-target <name>  target of --probe-check: rp2350 (default, openocd/sbdap_pico2.cfg) or lpc1115
                         (openocd/sbdap_lpc1115.cfg); without it the target of the earlier check in this folder
  --dry-run              only show the plan, write nothing but setup.log
  --restart              start again at step 0 (keeps repositories and tools, the old state goes to setup-state.txt.old)
  --resume               continue the earlier run in this folder (as without the option); stops if there is none
  --stop-after <step>    stop after this step, 0 to 7 (for tests)
  --help                 this text
'@
}

function Write-SbLog([string]$Text) {
    $line = '[{0}] {1}{2}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $Text, [Environment]::NewLine
    [System.IO.File]::AppendAllText($SbLog, $line, $SbUtf8)
}

function Write-SbSay([string]$Text) {
    if ($script:SbStep -eq '-') {
        [Console]::Out.WriteLine($Text)
        Write-SbLog $Text
    } else {
        [Console]::Out.WriteLine("[$script:SbStep] $Text")
        Write-SbLog "[$script:SbStep] $Text"
    }
}

function Write-SbWarn([string]$Text) {
    Write-SbSay "WARNING: $Text"
}

# Stops the script with a message; <code> 2 = stopped by a check or an answer, 4 = repository conflict, 5 = build
# check failed
function Stop-SbSetup([int]$Code, [string]$Text) {
    Write-SbSay "ERROR: $Text"
    $script:SbEnded = $true
    exit $Code
}

# Child processes and Ctrl+C. Windows sends Ctrl+C to every process of the console, most programs end by it. A program
# that ignores it keeps the script waiting, also when its parent ended (cmd.exe of a .cmd file): it holds the output
# of that call open and has no living parent any more. So the script notes every process it starts and their
# children, also those whose parent ended, once a second with their start time (a process ID can be used again).
# Three seconds after Ctrl+C each of them still running is ended (not the console host); the script then ends as
# after any other Ctrl+C. Stop() ends them at once and returns their names with those ended after Ctrl+C before.
# Only read and ended: processes of this script, nothing in the system.
$SbChildrenCode = @'
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;

namespace SbSetup {
    public static class Children {
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct ProcessEntry {
            public uint Size;
            public uint Usage;
            public uint ProcessId;
            public IntPtr HeapId;
            public uint ModuleId;
            public uint Threads;
            public uint ParentProcessId;
            public int PriorityBase;
            public uint Flags;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)]
            public string ExeFile;
        }

        [DllImport("kernel32.dll", SetLastError = true)]
        static extern IntPtr CreateToolhelp32Snapshot(uint flags, uint processId);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        static extern bool Process32FirstW(IntPtr snapshot, ref ProcessEntry entry);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        static extern bool Process32NextW(IntPtr snapshot, ref ProcessEntry entry);
        [DllImport("kernel32.dll")]
        static extern bool CloseHandle(IntPtr handle);

        class Known {
            public DateTime Start;
            public string Name;
        }

        static readonly object guard = new object();
        static readonly Dictionary<int, Known> known = new Dictionary<int, Known>();
        static readonly List<string> ended = new List<string>();
        static int self;
        static PosixSignalRegistration ctrlC;
        static PosixSignalRegistration ctrlBreak;
        public static int GraceMilliseconds = 3000;

        public static void Start() {
            self = Environment.ProcessId;
            known[self] = new Known { Start = Process.GetCurrentProcess().StartTime, Name = "" };
            Thread watch = new Thread(() => {
                while (true) {
                    Scan();
                    Thread.Sleep(1000);
                }
            });
            watch.IsBackground = true;
            watch.Start();
            ctrlC = PosixSignalRegistration.Create(PosixSignal.SIGINT, OnCtrl);
            ctrlBreak = PosixSignalRegistration.Create(PosixSignal.SIGQUIT, OnCtrl);
        }

        // Ctrl+C (SIGINT) or Ctrl+Break (SIGQUIT); not cancelled, PowerShell stops the script as well
        static void OnCtrl(PosixSignalContext context) {
            Scan();
            Thread later = new Thread(() => {
                Thread.Sleep(GraceMilliseconds);
                End();
            });
            later.IsBackground = true;
            later.Start();
        }

        static DateTime StartOf(int id) {
            try {
                using (Process process = Process.GetProcessById(id)) {
                    return process.StartTime;
                }
            } catch (Exception) {
                return DateTime.MinValue;
            }
        }

        // The processes of the system now: ID, parent, file name
        static List<ProcessEntry> Snapshot() {
            List<ProcessEntry> all = new List<ProcessEntry>();
            IntPtr snapshot = CreateToolhelp32Snapshot(2, 0);
            if (snapshot == new IntPtr(-1)) {
                return all;
            }
            try {
                ProcessEntry entry = new ProcessEntry();
                entry.Size = (uint)Marshal.SizeOf(typeof(ProcessEntry));
                bool more = Process32FirstW(snapshot, ref entry);
                while (more) {
                    all.Add(entry);
                    more = Process32NextW(snapshot, ref entry);
                }
            } finally {
                CloseHandle(snapshot);
            }
            return all;
        }

        static bool IsConsoleHost(string name) {
            return string.Equals(name, "conhost.exe", StringComparison.OrdinalIgnoreCase) ||
                   string.Equals(name, "OpenConsole.exe", StringComparison.OrdinalIgnoreCase);
        }

        // Notes the new children of known processes (Note)
        static void Scan() {
            List<ProcessEntry> all = Snapshot();
            lock (guard) {
                Note(known, self, all, StartOf);
            }
        }

        // First removes each noted process but <selfId> whose ID has another start time now: it ended, or its ID
        // belongs to another process now, whose children are not ours; an ended process gets no new children. Then
        // notes each process of <all> whose parent is noted and that started after it, again until there are none.
        // Limit: a child whose parent ends before the next look (within a second) is not noted.
        static void Note(Dictionary<int, Known> noted, int selfId, List<ProcessEntry> all,
                         Func<int, DateTime> startOf) {
            List<int> gone = new List<int>();
            foreach (KeyValuePair<int, Known> entry in noted) {
                if (entry.Key != selfId && startOf(entry.Key) != entry.Value.Start) {
                    gone.Add(entry.Key);
                }
            }
            foreach (int id in gone) {
                noted.Remove(id);
            }
            bool found = true;
            while (found) {
                found = false;
                foreach (ProcessEntry entry in all) {
                    int id = (int)entry.ProcessId;
                    Known parent;
                    if (noted.ContainsKey(id) || IsConsoleHost(entry.ExeFile) ||
                        !noted.TryGetValue((int)entry.ParentProcessId, out parent)) {
                        continue;
                    }
                    DateTime start = startOf(id);
                    if (start == DateTime.MinValue || start < parent.Start) {
                        continue;
                    }
                    noted[id] = new Known { Start = start, Name = entry.ExeFile };
                    found = true;
                }
            }
        }

        // The start time of <id> in <now>, DateTime.MinValue if it is not there
        static DateTime StartIn(Dictionary<int, DateTime> now, int id) {
            DateTime start;
            if (now.TryGetValue(id, out start)) {
                return start;
            }
            return DateTime.MinValue;
        }

        // Note with made-up processes, for the tests: the noted IDs with their start times, the processes now with
        // their parents and start times; returns the IDs noted afterwards, sorted
        public static int[] Accept(int selfId, int[] notedIds, DateTime[] notedStarts, int[] ids, int[] parents,
                                   DateTime[] starts) {
            Dictionary<int, Known> noted = new Dictionary<int, Known>();
            for (int i = 0; i < notedIds.Length; i++) {
                noted[notedIds[i]] = new Known { Start = notedStarts[i], Name = "" };
            }
            List<ProcessEntry> all = new List<ProcessEntry>();
            Dictionary<int, DateTime> now = new Dictionary<int, DateTime>();
            for (int i = 0; i < ids.Length; i++) {
                ProcessEntry entry = new ProcessEntry();
                entry.ProcessId = (uint)ids[i];
                entry.ParentProcessId = (uint)parents[i];
                entry.ExeFile = "test.exe";
                all.Add(entry);
                now[ids[i]] = starts[i];
            }
            Note(noted, selfId, all, id => StartIn(now, id));
            List<int> result = new List<int>(noted.Keys);
            result.Sort();
            return result.ToArray();
        }

        // Ends the noted processes that still run, their names go to ended
        static void End() {
            Scan();
            lock (guard) {
                foreach (KeyValuePair<int, Known> child in known) {
                    if (child.Key == self || StartOf(child.Key) != child.Value.Start) {
                        continue;
                    }
                    try {
                        using (Process process = Process.GetProcessById(child.Key)) {
                            process.Kill();
                            ended.Add(child.Value.Name + " (" + child.Key + ")");
                        }
                    } catch (Exception) {
                    }
                }
            }
        }

        public static string[] Stop() {
            End();
            lock (guard) {
                string[] names = ended.ToArray();
                ended.Clear();
                return names;
            }
        }
    }
}
'@
$SbWatch = $false

# Starts the watch of the child processes (SbChildrenCode); without it Stop-SbChildren looks for them by their parent
function Start-SbChildren {
    try {
        Add-Type -TypeDefinition $SbChildrenCode
        [SbSetup.Children]::Start()
        $script:SbWatch = $true
    } catch {
        Write-SbLog "child processes, no watch: $_"
    }
}

# Ends the child processes of this script with their children (curl, git, cmake, ninja, the IDE), not the console
# host; after Ctrl+C they have mostly ended already, as Windows sends it to every process of the console
function Stop-SbChildren {
    if ($script:SbWatch) {
        foreach ($name in [SbSetup.Children]::Stop()) {
            Write-SbLog "ending the child process $name"
        }
        return
    }
    try {
        $all = @(Get-CimInstance -ClassName Win32_Process -ErrorAction Stop)
    } catch {
        Write-SbLog "child processes: $_"
        return
    }
    $parents = @([uint32]$PID)
    $ids = [System.Collections.Generic.List[uint32]]::new()
    $found = @()
    while ($parents.Count -gt 0) {
        $children = @($all | Where-Object { $_.ParentProcessId -in $parents -and $_.ProcessId -ne $PID -and
                                            $_.Name -ne 'conhost.exe' -and -not $ids.Contains($_.ProcessId) })
        foreach ($child in $children) {
            $ids.Add($child.ProcessId)
        }
        $found += $children
        $parents = @($children | ForEach-Object { $_.ProcessId })
    }
    foreach ($child in $found) {
        Write-SbLog "ending the child process $($child.Name) ($($child.ProcessId))"
        Stop-Process -Id $child.ProcessId -Force -ErrorAction SilentlyContinue
    }
}

# Ctrl+C: ends the child processes, notes the step in setup.log and on the console. The state keeps the done steps,
# the next start continues at the first open step as after any other stop.
function Write-SbInterrupted {
    Stop-SbChildren
    Write-SbSay "interrupted in step $script:SbStep (Ctrl+C); start the script again to continue (--resume)"
}

# A program ended because of Ctrl+C: the script ends as well, with 130
function Stop-SbInterrupted {
    Write-SbInterrupted
    $script:SbEnded = $true
    exit 130
}

# Runs a program, its output goes to the console and to the log; returns its exit code. <Environment> sets
# environment variables for this program only ($null removes one), <Dir> is its working folder. A program that Ctrl+C
# ended stops the script (exit code 130).
function Invoke-SbLogged {
    param([string]$Exe, [string[]]$Arguments = @(), [string]$Dir = '', [hashtable]$Environment = @{})
    $saved = @{}
    $code = 0
    Write-SbLog "> $Exe $($Arguments -join ' ')"
    foreach ($key in $Environment.Keys) {
        $saved[$key] = [Environment]::GetEnvironmentVariable($key)
        [Environment]::SetEnvironmentVariable($key, $Environment[$key])
    }
    if ($Dir -ne '') {
        Push-Location -LiteralPath $Dir
    }
    try {
        & $Exe @Arguments 2>&1 | ForEach-Object {
            $line = "$_"
            [Console]::Out.WriteLine($line)
            Write-SbLog $line
        }
        $code = $LASTEXITCODE
    } catch {
        Write-SbLog "$_"
        [Console]::Out.WriteLine("$_")
        $code = 127
    } finally {
        if ($Dir -ne '') {
            Pop-Location
        }
        foreach ($key in $saved.Keys) {
            [Environment]::SetEnvironmentVariable($key, $saved[$key])
        }
    }
    if ($code -eq $SbCtrlCExit) {
        Stop-SbInterrupted
    }
    return $code
}

# Asks <question>; the answer is in SbAnswer, Enter or --yes takes the default. Without any input (end of file) the
# default is taken too and SbAnswerEof is set; only use this for harmless defaults.
function Read-SbAnswer([string]$Question, [string]$Default) {
    $script:SbAnswerEof = $false
    if ($script:SbYes) {
        $script:SbAnswer = $Default
        Write-SbLog "$Question -> $Default (--yes)"
        return
    }
    [Console]::Out.Write("$Question [$Default]: ")
    $line = [Console]::In.ReadLine()
    if ($null -eq $line) {
        [Console]::Out.WriteLine()
        $script:SbAnswerEof = $true
        $line = ''
    }
    if ($line -eq '') {
        $line = $Default
    }
    $script:SbAnswer = $line
    if ($script:SbAnswerEof) {
        Write-SbLog "$Question -> (no answer)"
    } else {
        Write-SbLog "$Question -> $line"
    }
}

# Asks a yes/no question <question>, default <y|n>: true for yes. Without any input the answer is no, whatever the
# default (a yes may continue on an untested system).
function Confirm-SbQuestion([string]$Question, [string]$Default) {
    $hint = 'y/N'
    if ($Default -eq 'y') {
        $hint = 'Y/n'
    }
    Read-SbAnswer "$Question ($hint)" $Default
    if ($script:SbAnswerEof) {
        Write-SbSay 'no answer, taken as no'
        return $false
    }
    return ($script:SbAnswer -eq 'y' -or $script:SbAnswer -eq 'yes')
}

# True if version <a> >= <b> (numeric parts, suffixes such as -rc1 are ignored)
function Test-SbVersionGe([string]$A, [string]$B) {
    $x = ($A -split '[-+~]')[0] -split '\.'
    $y = ($B -split '[-+~]')[0] -split '\.'
    for ($i = 0; $i -lt 3; $i++) {
        $p = 0
        $q = 0
        if ($i -lt $x.Count) {
            $p = [int64]('0' + ($x[$i] -replace '[^0-9]', ''))
        }
        if ($i -lt $y.Count) {
            $q = [int64]('0' + ($y[$i] -replace '[^0-9]', ''))
        }
        if ($p -gt $q) {
            return $true
        } elseif ($p -lt $q) {
            return $false
        }
    }
    return $true
}

# True if <url> is a local path (not scheme://... and not user@host:...)
function Test-SbLocalPath([string]$Url) {
    return (-not $Url.Contains('://') -and $Url -notmatch '^[^/\\]+@[^/\\]+:')
}

# Full path of a local path, without a trailing separator
function Get-SbFullPath([string]$Path) {
    return [System.IO.Path]::GetFullPath($Path).TrimEnd('\', '/')
}

# Compares two repository URLs; local paths are compared as full paths, without case
function Test-SbSameUrl([string]$A, [string]$B) {
    if ($A -ceq $B) {
        return $true
    }
    if ((Test-SbLocalPath $A) -and (Test-SbLocalPath $B) -and (Test-Path -LiteralPath $A -PathType Container) -and
        (Test-Path -LiteralPath $B -PathType Container)) {
        return ((Get-SbFullPath $A) -eq (Get-SbFullPath $B))
    }
    return $false
}

function Get-SbWindowsBuild {
    if ($env:SB_SETUP_FAKE_WINDOWS_BUILD) {
        return [int]$env:SB_SETUP_FAKE_WINDOWS_BUILD
    }
    return [Environment]::OSVersion.Version.Build
}

function Get-SbWindowsName([int]$Build) {
    if ($Build -ge $SbMinWindowsBuild) {
        return "Windows 11 (build $Build)"
    }
    if ($Build -ge 10240) {
        return "Windows 10 (build $Build)"
    }
    return "Windows (build $Build)"
}

function Get-SbArch {
    if ($env:SB_SETUP_ARCH) {
        return $env:SB_SETUP_ARCH
    }
    return [System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString()
}

function Get-SbFreeKb {
    if ($env:SB_SETUP_FAKE_FREE_KB) {
        return [int64]$env:SB_SETUP_FAKE_FREE_KB
    }
    return [int64]([System.IO.DriveInfo]::new([System.IO.Path]::GetPathRoot($SbRoot)).AvailableFreeSpace / 1024)
}

# Folder of the MCUXpresso IDE installations (NXP installs to C:\nxp\MCUXpressoIDE_<version>)
function Get-SbMcuxBase {
    if ($env:SB_SETUP_FAKE_MCUXPRESSO_BASE) {
        return $env:SB_SETUP_FAKE_MCUXPRESSO_BASE
    }
    return (Join-Path $env:SystemDrive 'nxp')
}

# Folder of the pinned MCUXpresso IDE
function Get-SbMcuxDir([string]$Version) {
    return (Join-Path (Get-SbMcuxBase) "MCUXpressoIDE_$Version")
}

function Test-SbNet {
    switch ($env:SB_SETUP_FAKE_NET) {
        'ok' { return $true }
        'fail' { return $false }
    }
    & $SbCurl --head --silent --fail --max-time 15 --output NUL https://github.com 2>$null
    return ($LASTEXITCODE -eq 0)
}

function Get-SbLongPaths {
    if ($env:SB_SETUP_FAKE_LONG_PATHS) {
        return $env:SB_SETUP_FAKE_LONG_PATHS
    }
    try {
        return [string](Get-ItemPropertyValue -Path 'HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem' `
                            -Name LongPathsEnabled)
    } catch {
        return '0'
    }
}

# Version of the CMake in PATH, empty if there is none
function Get-SbSystemCmakeVersion {
    if ($env:SB_SETUP_FAKE_CMAKE_VERSION) {
        if ($env:SB_SETUP_FAKE_CMAKE_VERSION -ne 'none') {
            return $env:SB_SETUP_FAKE_CMAKE_VERSION
        }
        return ''
    }
    $cmake = Get-Command cmake -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($null -eq $cmake) {
        return ''
    }
    return ((Get-SbFirstLine $cmake.Source @('--version')) -split ' ')[-1]
}

function Get-SbPathCommand([string]$Name) {
    $found = Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($null -eq $found) {
        return ''
    }
    return $found.Source
}

# git in PATH, empty if there is none
function Get-SbPathGit {
    if ($env:SB_SETUP_FAKE_GIT_IN_PATH -eq 'none') {
        return ''
    }
    return (Get-SbPathCommand 'git.exe')
}

# Host compiler for the host tests in PATH, empty if there is none
function Get-SbHostCompiler {
    if ($env:SB_SETUP_FAKE_HOST_COMPILER -eq 'none') {
        return ''
    }
    foreach ($name in @('g++.exe', 'clang++.exe', 'cl.exe')) {
        $found = Get-SbPathCommand $name
        if ($found -ne '') {
            return $found
        }
    }
    return ''
}

# Reads <file> (KEY=VALUE, rules in its header) into SbPin
function Read-SbPins([string]$File) {
    $script:SbPin = @{}
    $number = 0
    foreach ($raw in [System.IO.File]::ReadAllLines($File)) {
        $number++
        $line = $raw.TrimEnd("`r")
        if ($line -match '^\s*(#.*)?$') {
            continue
        }
        if ($line -match '[\[\];]') {
            Stop-SbSetup 2 "${File}:${number}: unsupported character"
        }
        if ($line -cnotmatch '^([A-Z0-9_]+)=(.*)$') {
            Stop-SbSetup 2 "${File}:${number}: expected KEY=VALUE, found '$line'"
        }
        if ($script:SbPin.ContainsKey($Matches[1])) {
            Stop-SbSetup 2 "${File}:${number}: duplicate key $($Matches[1])"
        }
        $script:SbPin[$Matches[1]] = $Matches[2]
    }
}

function Get-SbPinValue([string]$Key) {
    if ($script:SbPin.ContainsKey($Key)) {
        return $script:SbPin[$Key]
    }
    return ''
}

# Checks the Windows download pins of <tool> (CMAKE, ARM_GNU, NINJA): they exist, the base URL or the file name
# contains the version, the base URL is HTTPS and the SHA-256 has 64 lower-case hex digits
function Test-SbDownloadPins([string]$File, [string]$Tool) {
    foreach ($key in @("${Tool}_VERSION", "${Tool}_BASE_URL", "${Tool}_WINDOWS_X86_64_FILE",
                       "${Tool}_WINDOWS_X86_64_SHA256")) {
        if ((Get-SbPinValue $key) -eq '') {
            Stop-SbSetup 2 "${File}: missing value for $key"
        }
    }
    $version = $script:SbPin["${Tool}_VERSION"]
    $base = $script:SbPin["${Tool}_BASE_URL"]
    $name = $script:SbPin["${Tool}_WINDOWS_X86_64_FILE"]
    if (-not $base.Contains($version) -and -not $name.Contains($version)) {
        Stop-SbSetup 2 "${File}: neither ${Tool}_BASE_URL nor ${Tool}_WINDOWS_X86_64_FILE contains $version"
    }
    if (-not $base.StartsWith('https://')) {
        Stop-SbSetup 2 "${File}: ${Tool}_BASE_URL must start with https://"
    }
    if ($name -match '[/\\]') {
        Stop-SbSetup 2 "${File}: ${Tool}_WINDOWS_X86_64_FILE is not a file name"
    }
    if ($script:SbPin["${Tool}_WINDOWS_X86_64_SHA256"] -cnotmatch '^[0-9a-f]{64}$') {
        Stop-SbSetup 2 "${File}: ${Tool}_WINDOWS_X86_64_SHA256 is not a SHA-256 (64 lower-case hex digits)"
    }
}

# State file: one KEY=VALUE per line, read without executing it
function Read-SbState {
    if (-not (Test-Path -LiteralPath $SbState -PathType Leaf)) {
        return
    }
    foreach ($raw in [System.IO.File]::ReadAllLines($SbState)) {
        $line = $raw.TrimEnd("`r")
        if ($line.StartsWith('#') -or -not $line.Contains('=')) {
            continue
        }
        $key = $line.Substring(0, $line.IndexOf('='))
        $value = $line.Substring($line.IndexOf('=') + 1)
        if ($key -eq 'done') {
            $script:SbDone.Add($value)
        } else {
            $script:SbStateValues[$key] = $value
        }
    }
}

function Save-SbState {
    if ($script:SbDryRun) {
        return
    }
    $lines = [System.Collections.Generic.List[string]]::new()
    $lines.Add("# State of selfbus-setup.ps1, written $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss'). Use --restart to " +
               'start again.')
    $options = [string[]]@($script:SbOpt.Keys | ForEach-Object { "option.$_=$($script:SbOpt[$_])" })
    [Array]::Sort($options, [StringComparer]::Ordinal)
    $lines.AddRange($options)
    $values = [string[]]@($script:SbStateValues.Keys | Where-Object { -not $_.StartsWith('option.') } |
                          ForEach-Object { "$_=$($script:SbStateValues[$_])" })
    [Array]::Sort($values, [StringComparer]::Ordinal)
    $lines.AddRange($values)
    foreach ($step in $script:SbDone) {
        $lines.Add("done=$step")
    }
    [System.IO.File]::WriteAllLines("$SbState.tmp", $lines, $SbUtf8)
    Move-Item -LiteralPath "$SbState.tmp" -Destination $SbState -Force
}

function Test-SbStepDone([string]$Step) {
    return $script:SbDone.Contains($Step)
}

function Set-SbStepDone([string]$Step) {
    if (-not (Test-SbStepDone $Step)) {
        $script:SbDone.Add($Step)
    }
    Save-SbState
}

function Get-SbStateValue([string]$Key) {
    if ($script:SbStateValues.Contains($Key)) {
        return $script:SbStateValues[$Key]
    }
    return ''
}

# A state value for the report, ? if there is none
function Get-SbReportValue([string]$Key) {
    $value = Get-SbStateValue $Key
    if ($value -eq '') {
        return '?'
    }
    return $value
}

# Takes the options of an earlier run; an option given now must match it. An empty value was not chosen yet, so the
# option given now counts. The profile custom was called eigen before; a state with that name continues as custom.
function Merge-SbStateOptions {
    if ((Get-SbStateValue 'option.profile') -eq 'eigen') {
        $script:SbStateValues['option.profile'] = 'custom'
        Write-SbSay 'the earlier run used the profile eigen, now called custom'
    }
    foreach ($key in @($script:SbOpt.Keys)) {
        $stored = Get-SbStateValue "option.$key"
        if ($stored -eq '') {
            continue
        }
        if ($script:SbCli.ContainsKey($key) -and $script:SbOpt[$key] -cne $stored) {
            Stop-SbSetup 2 ("option $key is '$($script:SbOpt[$key])', the earlier run used '$stored'. Use --restart " +
                            'to start again.')
        }
        $script:SbOpt[$key] = $stored
    }
}

function Get-SbLibDir {
    return (Join-Path $SbRoot 'repos\software-arm-lib')
}

# Earlier layout: the library was cloned into the submodule path software-arm-lib of the apps. With a clone there and
# none next to the apps the setup stops and tells how to move it; nothing is moved or removed. With both, it only
# warns that the old clone is not used.
function Test-SbOldLayout {
    $old = Join-Path $SbAppsDir 'software-arm-lib'
    $lib = Get-SbLibDir
    if (-not (Test-Path -LiteralPath (Join-Path $old '.git'))) {
        return
    }
    if (Test-Path -LiteralPath $lib) {
        Write-SbWarn ("$old is a library clone of the earlier layout and is not used; the library is $lib. " +
                      'Move or remove the old clone yourself.')
        return
    }
    Stop-SbSetup 4 ("the library is in $old, the submodule path of the earlier layout. It belongs next to the " +
                    "apps now: $lib. Nothing changed. Move it (Move-Item '$old' '$lib') and run the setup again " +
                    'with --restart, so that the workspace, selfbus-env and the build check take the new path.')
}

# True if <url> needs no network (local path or file://)
function Test-SbOfflineUrl([string]$Url) {
    return ((Test-SbLocalPath $Url) -or $Url.StartsWith('file://'))
}

function Test-SbNeedNetwork {
    return ($script:SbOpt.profile -ne 'custom' -or -not (Test-SbOfflineUrl $script:SbOpt.lib_url) -or
            -not (Test-SbOfflineUrl $script:SbOpt.apps_url))
}

function Read-SbArguments([string[]]$Arguments) {
    $i = 0
    while ($i -lt $Arguments.Count) {
        $arg = $Arguments[$i]
        if ($arg -cin @('--profile', '--lib-url', '--lib-branch', '--apps-url', '--apps-branch', '--ide',
                        '--stop-after', '--probe-target')) {
            if ($i + 1 -ge $Arguments.Count) {
                Stop-SbSetup 2 "$arg needs a value"
            }
            if ($arg -ceq '--stop-after') {
                $script:SbStopAfter = $Arguments[$i + 1]
            } elseif ($arg -ceq '--probe-target') {
                $script:SbProbeTarget = $Arguments[$i + 1]
            } else {
                $key = $arg.Substring(2).Replace('-', '_')
                $script:SbOpt[$key] = $Arguments[$i + 1]
                $script:SbCli[$key] = $true
            }
            $i += 2
            continue
        }
        switch -CaseSensitive ($arg) {
            '--yes' { $script:SbYes = $true }
            '--allow-sudo' { Write-SbLog '--allow-sudo has no effect on Windows' }
            '--force-distro' { $script:SbOpt.force_distro = '1'; $script:SbCli.force_distro = $true }
            '--with-host-tests' { $script:SbOpt.with_host_tests = '1'; $script:SbCli.with_host_tests = $true }
            '--no-download' { $script:SbOpt.no_download = '1'; $script:SbCli.no_download = $true }
            '--no-rp' { $script:SbOpt.no_rp = '1'; $script:SbCli.no_rp = $true }
            '--no-debug' { $script:SbOpt.no_debug = '1'; $script:SbCli.no_debug = $true }
            '--dry-run' { $script:SbDryRun = $true }
            '--probe-check' { $script:SbProbeCheck = $true }
            '--restart' { $script:SbRestart = $true }
            '--resume' { $script:SbResume = $true }
            { $_ -ceq '--help' -or $_ -ceq '-h' } {
                Show-SbUsage
                $script:SbEnded = $true
                exit 0
            }
            default {
                [Console]::Error.WriteLine((Show-SbUsage) -join [Environment]::NewLine)
                Stop-SbSetup 2 "unknown option $arg"
            }
        }
        $i++
    }
    if ($script:SbOpt.profile -ne '' -and -not $SbProfileText.Contains($script:SbOpt.profile)) {
        Stop-SbSetup 2 "unknown profile '$($script:SbOpt.profile)', choose one of: $($SbProfiles -join ' ')"
    }
    foreach ($key in @('lib_url', 'lib_branch', 'apps_url', 'apps_branch')) {
        if ($script:SbCli.ContainsKey($key)) {
            if ($script:SbOpt.profile -eq '') {
                $script:SbOpt.profile = 'custom'
                $script:SbCli.profile = $true
            } elseif ($script:SbOpt.profile -ne 'custom') {
                Stop-SbSetup 2 "--$($key.Replace('_', '-')) is only used with --profile custom"
            }
        }
    }
    foreach ($key in @('lib_url', 'apps_url')) {
        $value = $script:SbOpt[$key]
        if ($value -ne '' -and (Test-SbLocalPath $value) -and -not [System.IO.Path]::IsPathFullyQualified($value)) {
            $script:SbOpt[$key] = Join-Path $SbStartDir $value
        }
    }
    if ($script:SbOpt.ide -ne '') {
        Test-SbIdeChoice $script:SbOpt.ide
    }
    if ($script:SbStopAfter -ne '' -and $script:SbStopAfter -cnotmatch '^[0-7]$') {
        Stop-SbSetup 2 '--stop-after needs a step 0 to 7'
    }
    if ($script:SbProbeTarget -ne '') {
        if (-not $script:SbProbeCheck) {
            Stop-SbSetup 2 '--probe-target is only used with --probe-check'
        }
        if ($script:SbProbeTarget -cnotin $SbProbeTargets) {
            Stop-SbSetup 2 ("unknown probe target '$($script:SbProbeTarget)', choose one of: " +
                            "$($SbProbeTargets -join ' ')")
        }
    }
}

# The target of the probe check: --probe-target, else the one of the earlier check in the state, else rp2350. It goes
# to the state, so that a run again checks the same target.
function Select-SbProbeTarget {
    if (-not $script:SbProbeCheck) {
        return
    }
    if ($script:SbProbeTarget -eq '') {
        $script:SbProbeTarget = Get-SbStateValue 'probe.target'
        if ($script:SbProbeTarget -eq '') {
            $script:SbProbeTarget = 'rp2350'
        }
        if ($script:SbProbeTarget -cnotin $SbProbeTargets) {
            Stop-SbSetup 2 "unknown probe target '$($script:SbProbeTarget)' in $SbState; use --probe-target"
        }
    }
    $script:SbStateValues['probe.target'] = $script:SbProbeTarget
    Write-SbSay "probe check target: $($script:SbProbeTarget) (openocd/$($SbProbeCfg[$script:SbProbeTarget]))"
}

# Stops unless <ide> is one of SbIdes
function Test-SbIdeChoice([string]$Ide) {
    if ($Ide -cnotin $SbIdes) {
        Stop-SbSetup 2 "unknown IDE '$Ide', choose one of: $($SbIdes -join ' ')"
    }
}

# The MCUXpresso IDE needs the developer: the download with an NXP account, administrator rights and the license of
# the installer
function Test-SbMcuxNotYes {
    if ($script:SbYes -and $script:SbOpt.ide -eq 'mcuxpresso') {
        Stop-SbSetup 2 ('--ide mcuxpresso does not work with --yes: the download needs your NXP account, the ' +
                        'installer administrator rights (UAC) and your answer to its license; start without --yes')
    }
}

# The MCUXpresso IDE goes to C:\nxp, maybe another drive: stops if it has less than SbMcuxMinFreeGb free; a dry run
# only warns
function Test-SbMcuxSpace {
    $base = Get-SbMcuxBase
    if ($env:SB_SETUP_FAKE_MCUXPRESSO_FREE_KB) {
        $free = [int64]$env:SB_SETUP_FAKE_MCUXPRESSO_FREE_KB
    } else {
        $free = [int64]([System.IO.DriveInfo]::new([System.IO.Path]::GetPathRoot($base)).AvailableFreeSpace / 1024)
    }
    $gb = [int64][Math]::Floor($free / 1024 / 1024)
    if ($free -lt $SbMcuxMinFreeGb * 1024 * 1024) {
        $text = "only $gb GB free on the drive of $base, the MCUXpresso IDE needs $SbMcuxMinFreeGb GB there"
        if ($script:SbDryRun) {
            Write-SbWarn "$text; the setup would stop here"
            return
        }
        Stop-SbSetup 2 $text
    }
    Write-SbSay "free space on the drive of ${base}: $gb GB, $SbMcuxMinFreeGb GB needed for the MCUXpresso IDE"
}

# Stops if there is less free space than the setup with <ide> needs, warns if little is left for more builds. A dry
# run writes only setup.log, so it only warns.
function Test-SbFreeSpace([string]$Ide) {
    $free = Get-SbFreeKb
    $gb = [int64][Math]::Floor($free / 1024 / 1024)
    $min = $SbMinFreeGb[$Ide]
    $size = $SbSetupSize[$Ide]
    if ($free -lt $min * 1024 * 1024) {
        $text = "only $gb GB free in $SbRoot, $min GB are needed"
        if ($script:SbDryRun) {
            Write-SbWarn "$text ($size); the setup would stop here"
            return
        }
        Stop-SbSetup 2 "$text ($size)"
    }
    Write-SbSay "free space: $gb GB, $min GB needed $($SbIdeWith[$Ide])"
    if ($free -lt $SbWarnFreeGb[$Ide] * 1024 * 1024) {
        Write-SbWarn ("less than $($SbWarnFreeGb[$Ide]) GB free: enough for this setup ($size), but little room " +
                      'for more builds')
    }
}

# Step 0: Windows version, architecture, free space, network, long paths, tools
function Invoke-SbStep0 {
    if (-not $IsWindows) {
        Stop-SbSetup 2 'this script is for Windows, use selfbus-setup.sh on Linux'
    }
    $build = Get-SbWindowsBuild
    $name = Get-SbWindowsName $build
    if ($build -ge $SbMinWindowsBuild) {
        Write-SbSay "${name}: supported"
    } else {
        Write-SbWarn "$name is not tested, only Windows 11 is"
        if ($script:SbOpt.force_distro -eq '1') {
            Write-SbSay 'continuing because of --force-distro'
        } elseif (Confirm-SbQuestion 'Continue on a Windows version that is not tested?' 'n') {
            $script:SbOpt.force_distro = '1'
        } else {
            Stop-SbSetup 2 'stopped on a Windows version that is not tested (--force-distro continues anyway)'
        }
    }
    $arch = Get-SbArch
    if ($arch -eq 'Arm64') {
        Stop-SbSetup 2 ('architecture ARM64 is not supported: script/tool-pins.txt has the Windows downloads (Arm ' +
                        'GNU Toolchain, Ninja, CMake, Git) only for x64')
    }
    if ($arch -ne 'X64') {
        Stop-SbSetup 2 ("architecture $arch is not supported: script/tool-pins.txt has the Windows downloads only " +
                        'for x64')
    }
    Write-SbSay 'architecture x64: supported'
    # An IDE that step 5 asks for is counted as the default
    $ide = $script:SbOpt.ide
    if ($ide -eq '') {
        $ide = $SbDefaultIde
    }
    Test-SbFreeSpace $ide
    if ($ide -eq 'mcuxpresso') {
        Test-SbMcuxSpace
    }
    if (Test-SbNet) {
        Write-SbSay 'network: github.com reachable'
    } elseif (Test-SbNeedNetwork) {
        Stop-SbSetup 2 ('github.com is not reachable (curl.exe --head https://github.com failed); check the network ' +
                        'or proxy')
    } else {
        Write-SbWarn 'github.com is not reachable; the local repositories of the profile custom do not need it'
    }
    if ((Get-SbLongPaths) -eq '1') {
        Write-SbSay 'long paths: enabled (LongPathsEnabled=1)'
    } else {
        Write-SbSay 'long paths: off (LongPathsEnabled=0, not changed)'
    }
    Write-SbSay "folder path: $($SbRoot.Length) characters"
    # Only a warning: the limit is measured at one project
    if ($SbRoot.Length -gt $SbLongFolderPath) {
        Write-SbWarn ("the folder path is longer than $SbLongFolderPath characters: a build may hit the limit of " +
                      '260 characters, which the Arm GNU Toolchain keeps also with long paths enabled; a short ' +
                      'folder such as C:\sb avoids that')
    }
    foreach ($tool in @('curl.exe', 'tar.exe')) {
        if (-not (Test-Path -LiteralPath (Join-Path $SbSystem32 $tool))) {
            Stop-SbSetup 2 "$SbSystem32\$tool is missing, it comes with Windows 10 1803 and later"
        }
    }
    Write-SbSay 'tools: curl.exe, tar.exe found'
    $git = Get-SbPathGit
    if ($git -ne '') {
        Write-SbSay "git: $git"
    } else {
        Write-SbSay 'git: none in PATH, step 3 takes MinGit'
    }
}

# Step 1: profile
function Invoke-SbStep1 {
    if ($script:SbOpt.profile -eq '') {
        if (-not $script:SbYes) {
            Write-SbSay 'profiles:'
            foreach ($name in $SbProfiles) {
                [Console]::Out.WriteLine(('  {0,-10} {1}' -f $name, $SbProfileText[$name]))
            }
        }
        Read-SbAnswer 'Profile' $SbDefaultProfile
        if (-not $SbProfileText.Contains($script:SbAnswer)) {
            Stop-SbSetup 2 "unknown profile '$script:SbAnswer', choose one of: $($SbProfiles -join ' ')"
        }
        $script:SbOpt.profile = $script:SbAnswer
    }
    $name = $script:SbOpt.profile
    if ($name -eq 'custom') {
        foreach ($key in @('lib_url', 'lib_branch', 'apps_url', 'apps_branch')) {
            if ($script:SbOpt[$key] -eq '') {
                if ($script:SbYes) {
                    Stop-SbSetup 2 "the profile custom needs --$($key.Replace('_', '-'))"
                }
                Read-SbAnswer $key.Replace('_', ' ') ''
                if ($script:SbAnswer -eq '') {
                    Stop-SbSetup 2 "the profile custom needs a $($key.Replace('_', ' '))"
                }
                $script:SbOpt[$key] = $script:SbAnswer
            }
        }
    } else {
        $script:SbOpt.lib_url = $SbProfileLibUrl[$name]
        $script:SbOpt.lib_branch = $SbProfileLibBranch[$name]
        $script:SbOpt.apps_url = $SbProfileAppsUrl[$name]
        $script:SbOpt.apps_branch = $SbProfileAppsBranch[$name]
    }
    if ($name -eq 'selfbus' -or $name -eq 'darthyson') {
        Write-SbWarn "the profile $name may not contain script/build-lpc.cmake yet; step 7 then reports it as FAIL"
        Write-SbWarn ("the apps of the profile $name still use the submodule layout: their IDE projects and CMake " +
                      'do not find the library in repos\software-arm-lib, so the apps are to look at only')
    }
    if ($name -ne 'custom') {
        Write-SbWarn ("the library of the profile $name may not have the Windows CMake pin in script/tool-pins.txt " +
                      'yet; step 4 then needs a CMake 3.28 or newer in PATH')
        if ($script:SbOpt.ide -ne 'none') {
            Write-SbWarn ("the library of the profile $name may not have the Windows IDE pins in " +
                          'script/tool-pins.txt yet; step 5 then stops, --ide none leaves the IDE out')
        }
    }
    Write-SbSay "profile $name"
    Write-SbSay "  lib:  $($script:SbOpt.lib_url) ($($script:SbOpt.lib_branch))"
    Write-SbSay "  apps: $($script:SbOpt.apps_url) ($($script:SbOpt.apps_branch))"
}

# Step 2: system packages
function Invoke-SbStep2 {
    Write-SbSay 'system packages: not needed on Windows'
}

# Downloads <url> to downloads\<file> and checks its SHA-256; a wrong hash removes the file. <FileAllowed> only when
# a test hook gives the URL.
function Save-SbDownload([string]$Url, [string]$File, [string]$Sha256, [bool]$FileAllowed) {
    $proto = '=https'
    # Only HTTPS, also after redirects; file:// only for the test hooks
    if ($FileAllowed) {
        $proto = '=https,file'
    }
    $target = Join-Path $SbDownloads $File
    $part = "$target.part"
    $null = New-Item -ItemType Directory -Force -Path $SbDownloads
    if (Test-Path -LiteralPath $target -PathType Leaf) {
        if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant() -ceq $Sha256) {
            Write-SbSay "$File already downloaded"
            return
        }
        Remove-Item -LiteralPath $target -Force
    }
    # Below 10 KB/s for 60 s or a connection attempt over 30 s ends as a timeout, which --retry repeats
    $stall = '60'
    $connect = '30'
    if ($env:SB_SETUP_FAKE_DOWNLOAD_TIMEOUT) {
        $stall = $env:SB_SETUP_FAKE_DOWNLOAD_TIMEOUT
        $connect = $env:SB_SETUP_FAKE_DOWNLOAD_TIMEOUT
    }
    Write-SbSay "downloading $Url"
    $code = Invoke-SbLogged $SbCurl @('--proto', $proto, '--proto-redir', '=https', '--fail', '--location', '--silent',
                                      '--show-error', '--speed-limit', '10240', '--speed-time', $stall,
                                      '--connect-timeout', $connect, '--retry', '2', '--output', $part, '--', $Url)
    if ($code -ne 0) {
        Remove-Item -LiteralPath $part -Force -ErrorAction SilentlyContinue
        Stop-SbSetup 2 "download of $Url failed (the connection may be too slow or broken)"
    }
    $actual = (Get-FileHash -LiteralPath $part -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -cne $Sha256) {
        Remove-Item -LiteralPath $part -Force
        Stop-SbSetup 2 "SHA-256 of $File is $actual, expected $Sha256. Nothing extracted."
    }
    Move-Item -LiteralPath $part -Destination $target -Force
}

# Extracts downloads\<file> (ZIP) and moves the folder that contains <probe> (the top folder of the archive or the
# archive itself) to <target>
function Expand-SbTool([string]$File, [string]$Probe, [string]$Target) {
    $tmp = Join-Path $SbToolsDir '.extract'
    if (Test-Path -LiteralPath $tmp) {
        Remove-Item -LiteralPath $tmp -Recurse -Force
    }
    $null = New-Item -ItemType Directory -Force -Path $tmp
    Write-SbSay "extracting $File (Microsoft Defender may slow this down)"
    try {
        [System.IO.Compression.ZipFile]::ExtractToDirectory((Join-Path $SbDownloads $File), $tmp)
    } catch {
        Write-SbLog "$_"
        Stop-SbSetup 2 "extracting $File failed"
    }
    $found = @()
    if (Test-Path -LiteralPath (Join-Path $tmp $Probe) -PathType Leaf) {
        $found += $tmp
    }
    foreach ($dir in Get-ChildItem -LiteralPath $tmp -Directory) {
        if (Test-Path -LiteralPath (Join-Path $dir.FullName $Probe) -PathType Leaf) {
            $found += $dir.FullName
        }
    }
    if ($found.Count -ne 1) {
        Remove-Item -LiteralPath $tmp -Recurse -Force
        Stop-SbSetup 2 "$File does not contain exactly one $Probe"
    }
    if (Test-Path -LiteralPath $Target) {
        Remove-Item -LiteralPath $Target -Recurse -Force
    }
    Move-Item -LiteralPath $found[0] -Destination $Target
    if (Test-Path -LiteralPath $tmp) {
        Remove-Item -LiteralPath $tmp -Recurse -Force
    }
}

# git for step 3 in SbGit: MinGit of an earlier run in tools\, then git in PATH, otherwise the pinned
# MinGit is downloaded to tools\git-<version>\
function Find-SbGit {
    $dir = Join-Path $SbToolsDir "git-$($SbGitPin.VERSION)"
    $exe = Join-Path $dir 'cmd\git.exe'
    $script:SbGit = ''
    if (Test-Path -LiteralPath $exe -PathType Leaf) {
        $script:SbGit = $exe
        Write-SbSay "git: MinGit $($SbGitPin.VERSION) in $dir"
    } elseif ((Get-SbPathGit) -ne '') {
        $script:SbGit = Get-SbPathGit
        $version = Get-SbFirstLine $script:SbGit @('--version')
        Write-SbSay "git: $version, $script:SbGit (from PATH)"
    } else {
        $url = "$($SbGitPin.BASE_URL)/$($SbGitPin.FILE)"
        if ($env:SB_SETUP_FAKE_GIT_BASE_URL) {
            $url = "$env:SB_SETUP_FAKE_GIT_BASE_URL/$($SbGitPin.FILE)"
        }
        if ($script:SbDryRun) {
            Write-SbSay "plan: download $url (SHA-256 $($SbGitPin.SHA256)) and extract MinGit to $dir"
            return
        }
        Save-SbDownload $url $SbGitPin.FILE $SbGitPin.SHA256 ([bool]$env:SB_SETUP_FAKE_GIT_BASE_URL)
        # The ZIP has cmd\git.exe at its top; extracted with tar.exe to a .part folder first, so that an interrupted
        # run is not taken for Git
        $part = Join-Path $SbToolsDir ".git-$($SbGitPin.VERSION).part"
        if (Test-Path -LiteralPath $part) {
            Remove-Item -LiteralPath $part -Recurse -Force
        }
        $null = New-Item -ItemType Directory -Force -Path $part
        Write-SbSay "extracting $($SbGitPin.FILE) to $dir (Microsoft Defender may slow this down)"
        $code = Invoke-SbLogged (Join-Path $SbSystem32 'tar.exe') @('-xf', (Join-Path $SbDownloads $SbGitPin.FILE),
                                                                     '-C', $part)
        if ($code -ne 0 -or -not (Test-Path -LiteralPath (Join-Path $part 'cmd\git.exe') -PathType Leaf)) {
            Stop-SbSetup 2 "extracting $($SbGitPin.FILE) failed or it contains no cmd\git.exe"
        }
        # A folder left there without cmd\git.exe (an earlier run, a virus scanner) would take the .part folder in it
        if (Test-Path -LiteralPath $dir) {
            Remove-Item -LiteralPath $dir -Recurse -Force
        }
        Move-Item -LiteralPath $part -Destination $dir
        if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) {
            Stop-SbSetup 2 "$exe is missing after extracting $($SbGitPin.FILE)"
        }
        $script:SbGit = $exe
        Write-SbSay "git: MinGit $($SbGitPin.VERSION) extracted to $dir"
    }
    $script:SbStateValues['tool.git'] = $script:SbGit
}

# Runs <exe> with <arguments> and returns its first output line, empty if it fails. The output is read as UTF-8
# (git writes paths with umlauts so), the code page of the console is restored after it. With -WithErrors the error
# output counts as well (OpenOCD writes its version there) and the first line is returned also if <exe> fails; the
# exit code is in SbFirstLineCode.
function Get-SbFirstLine([string]$Exe, [string[]]$Arguments, [switch]$WithErrors) {
    $lines = @(Get-SbLines $Exe $Arguments -WithErrors:$WithErrors)
    if ($lines.Count -eq 0) {
        return ''
    }
    return "$($lines[0])"
}

# Runs <exe> with <arguments> and returns its output lines as Get-SbFirstLine, none if it fails (with -WithErrors also
# then); the exit code is in SbFirstLineCode
function Get-SbLines([string]$Exe, [string[]]$Arguments, [switch]$WithErrors) {
    $saved = [Console]::OutputEncoding
    $lines = @()
    $code = 1
    try {
        [Console]::OutputEncoding = $SbUtf8
        if ($WithErrors) {
            $lines = @(& $Exe @Arguments 2>&1 | ForEach-Object { "$_".TrimEnd() } | Where-Object { $_ -ne '' })
        } else {
            $lines = @(& $Exe @Arguments 2>$null)
        }
        $code = $LASTEXITCODE
    } catch {
        $code = 127
        if ($WithErrors) {
            $lines = @("$_")
        }
    } finally {
        [Console]::OutputEncoding = $saved
    }
    $script:SbFirstLineCode = $code
    if ($code -ne 0 -and -not $WithErrors) {
        return @()
    }
    return [string[]]@($lines | ForEach-Object { "$_" })
}

# Runs git with <arguments> and returns its first output line, empty if it fails
function Get-SbGitLine([string[]]$Arguments) {
    return (Get-SbFirstLine $script:SbGit $Arguments)
}

# Clones <url> <branch> to <dir>, or checks that an existing clone has this origin and branch
function Copy-SbRepository([string]$What, [string]$Url, [string]$Branch, [string]$Dir) {
    if (Test-Path -LiteralPath (Join-Path $Dir '.git')) {
        $origin = Get-SbGitLine @('-C', $Dir, 'remote', 'get-url', 'origin')
        if ($origin -eq '') {
            $origin = '(none)'
        }
        $current = Get-SbGitLine @('-C', $Dir, 'symbolic-ref', '-q', '--short', 'HEAD')
        if ($current -eq '') {
            $current = '(detached)'
        }
        if (-not (Test-SbSameUrl $origin $Url) -or $current -cne $Branch) {
            Stop-SbSetup 4 ("${What}: $Dir exists with origin $origin and branch $current, expected $Url and " +
                            "$Branch. Nothing changed; move the folder away or choose the matching profile.")
        }
        Write-SbSay "${What}: existing clone kept ($Dir, $Branch)"
        return
    }
    if ((Test-Path -LiteralPath $Dir -PathType Container) -and
        @(Get-ChildItem -LiteralPath $Dir -Force).Count -gt 0) {
        Stop-SbSetup 4 "${What}: $Dir exists and is not empty, nothing changed"
    }
    if ($script:SbDryRun) {
        Write-SbSay "plan: git clone --branch $Branch $Url $Dir"
        return
    }
    Write-SbSay "${What}: cloning $Url ($Branch)"
    # core.longpaths only in this clone, Windows and the global Git configuration are not changed
    $code = Invoke-SbLogged $script:SbGit @('clone', '--config', 'core.longpaths=true', '--branch', $Branch, '--',
                                           $Url, $Dir)
    if ($code -ne 0) {
        Stop-SbSetup 4 "${What}: git clone of $Url ($Branch) failed"
    }
}

# Step 3: repositories
function Invoke-SbStep3 {
    $lib = Get-SbLibDir
    Find-SbGit
    if (-not $script:SbDryRun) {
        $null = New-Item -ItemType Directory -Force -Path (Join-Path $SbRoot 'repos')
    }
    if ($script:SbGit -eq '') {
        Write-SbSay "plan: clone the apps $($script:SbOpt.apps_url) ($($script:SbOpt.apps_branch)) to $SbAppsDir"
        Write-SbSay "plan: clone the library $($script:SbOpt.lib_url) ($($script:SbOpt.lib_branch)) to $lib"
        return
    }
    Copy-SbRepository 'apps' $script:SbOpt.apps_url $script:SbOpt.apps_branch $SbAppsDir
    # The library next to the apps (repos\software-arm-lib), where cmake/sblib_repo.cmake of the apps looks for it
    Copy-SbRepository 'lib' $script:SbOpt.lib_url $script:SbOpt.lib_branch $lib
    if ($script:SbDryRun) {
        return
    }
    $script:SbStateValues['hash.apps'] = Get-SbGitLine @('-C', $SbAppsDir, 'rev-parse', 'HEAD')
    $script:SbStateValues['hash.lib'] = Get-SbGitLine @('-C', $lib, 'rev-parse', 'HEAD')
    Write-SbSay "apps $($script:SbStateValues['hash.apps']) ($($script:SbOpt.apps_branch))"
    Write-SbSay "lib  $($script:SbStateValues['hash.lib']) ($($script:SbOpt.lib_branch))"
}

# Base URL of <tool> from its pin or its test hook SB_SETUP_FAKE_<tool>_BASE_URL
function Get-SbBaseUrl([string]$Tool) {
    $fake = [Environment]::GetEnvironmentVariable("SB_SETUP_FAKE_${Tool}_BASE_URL")
    if ($fake) {
        return $fake
    }
    return $script:SbPin["${Tool}_BASE_URL"]
}

# Step 4: one pinned tool <tool> of <pins> in tools\<dir>-<version>\ with <probe>; returns the folder
function Install-SbTool([string]$Pins, [string]$Tool, [string]$Name, [string]$Dir, [string]$Probe) {
    Test-SbDownloadPins $Pins $Tool
    $version = $script:SbPin["${Tool}_VERSION"]
    $target = Join-Path $SbToolsDir "$Dir-$version"
    $file = $script:SbPin["${Tool}_WINDOWS_X86_64_FILE"]
    $sha256 = $script:SbPin["${Tool}_WINDOWS_X86_64_SHA256"]
    $url = "$(Get-SbBaseUrl $Tool)/$file"
    if (Test-Path -LiteralPath (Join-Path $target $Probe) -PathType Leaf) {
        Write-SbSay "$Name $version already in $target"
    } elseif ($script:SbOpt.no_download -eq '1') {
        Stop-SbSetup 2 "$Name $version is not in $target and --no-download is set"
    } elseif ($script:SbDryRun) {
        Write-SbSay "plan: download $url (SHA-256 $sha256) and extract it to $target"
    } else {
        $fake = [bool][Environment]::GetEnvironmentVariable("SB_SETUP_FAKE_${Tool}_BASE_URL")
        Save-SbDownload $url $file $sha256 $fake
        Expand-SbTool $file $Probe $target
        Write-SbSay "$Name $version extracted to $target"
    }
    return $target
}

# Step 4: tools. CMake (only if the one in PATH is older than 3.28), the Arm GNU Toolchain and Ninja
function Invoke-SbStep4 {
    $lib = Get-SbLibDir
    $pins = Join-Path $lib 'script\tool-pins.txt'
    $havePins = Test-Path -LiteralPath $pins -PathType Leaf
    if ($script:SbDryRun -and -not $havePins) {
        Write-SbSay ('plan: download the Arm GNU Toolchain, Ninja and (if needed) CMake pinned in ' +
                     'script/tool-pins.txt of the library to tools\')
    } elseif (-not $havePins) {
        Stop-SbSetup 2 'the library has no script/tool-pins.txt with the pins of the Arm GNU Toolchain and Ninja'
    } else {
        Read-SbPins $pins
    }
    $version = Get-SbSystemCmakeVersion
    if ($version -ne '' -and (Test-SbVersionGe $version $SbMinCmake)) {
        $cmake = Get-SbPathCommand 'cmake'
        if ($cmake -eq '') {
            $cmake = 'cmake'
        }
        $script:SbStateValues['tool.cmake'] = $cmake
        Write-SbSay "CMake $version from PATH"
    } elseif ($havePins) {
        if ((Get-SbPinValue 'CMAKE_WINDOWS_X86_64_FILE') -eq '') {
            Stop-SbSetup 2 ("the CMake in PATH ($(if ($version) { $version } else { 'none' })) is older than " +
                            "$SbMinCmake and script/tool-pins.txt of the library has no Windows CMake pin; " +
                            "install CMake $SbMinCmake or newer")
        }
        $dir = Install-SbTool $pins 'CMAKE' 'CMake' 'cmake' 'bin\cmake.exe'
        $script:SbStateValues['tool.cmake'] = Join-Path $dir 'bin\cmake.exe'
    }
    if ($havePins) {
        $script:SbStateValues['tool.arm'] = Install-SbTool $pins 'ARM_GNU' 'Arm GNU Toolchain' 'arm-gnu-toolchain' `
                                                           'bin\arm-none-eabi-gcc.exe'
        $script:SbStateValues['tool.ninja'] = Install-SbTool $pins 'NINJA' 'Ninja' 'ninja' 'ninja.exe'
    }
    $gcc = Get-SbPathCommand 'arm-none-eabi-gcc'
    if ($gcc -ne '') {
        Write-SbSay ("note: $gcc is not used, the build check takes the Arm GNU Toolchain from tools\ for " +
                     'comparable images')
    }
    if ($env:ARM_TOOLCHAIN_PATH) {
        Write-SbSay "note: ARM_TOOLCHAIN_PATH=$env:ARM_TOOLCHAIN_PATH is not used by the build check"
    }
    if ($script:SbOpt.no_rp -eq '1') {
        Write-SbSay 'Pico SDK and picotool: skipped (--no-rp)'
        return
    }
    if (-not $havePins) {
        if ($script:SbDryRun) {
            Write-SbSay ('plan: clone the Pico SDK and download picotool as pinned in script/tool-pins.txt of the ' +
                         'library')
            return
        }
        Stop-SbSetup 2 ('the library has no script/tool-pins.txt with the Pico SDK and picotool pins (--no-rp ' +
                        'skips them)')
    }
    Install-SbPicoSdk $pins
    Install-SbPicotool $pins
}

# Checks the Git pins of <tool> (PICO_SDK): version, HTTPS URL and a commit of 40 lower-case hex digits
function Test-SbGitPins([string]$File, [string]$Tool) {
    foreach ($key in @("${Tool}_VERSION", "${Tool}_COMMIT", "${Tool}_GIT_URL")) {
        if ((Get-SbPinValue $key) -eq '') {
            Stop-SbSetup 2 "${File}: missing value for $key"
        }
    }
    if (-not $script:SbPin["${Tool}_GIT_URL"].StartsWith('https://')) {
        Stop-SbSetup 2 "${File}: ${Tool}_GIT_URL must start with https://"
    }
    if ($script:SbPin["${Tool}_COMMIT"] -cnotmatch '^[0-9a-f]{40}$') {
        Stop-SbSetup 2 "${File}: ${Tool}_COMMIT is not a commit (40 lower-case hex digits)"
    }
}

# git for the steps after step 3: the one of step 3 (also of an earlier run), otherwise as step 3 finds it
function Get-SbGitForTools {
    if ($script:SbGit -eq '') {
        $script:SbGit = Get-SbStateValue 'tool.git'
    }
    if ($script:SbGit -eq '' -or -not (Test-Path -LiteralPath $script:SbGit -PathType Leaf)) {
        Find-SbGit
    }
    return $script:SbGit
}

# Step 4: the Pico SDK at the pinned tag in tools\pico-sdk-<version>\, without submodules (as on Linux: the RP2350
# builds need none of them). Cloned to a .part folder, renamed only after the commit check against the pin.
function Install-SbPicoSdk([string]$Pins) {
    Test-SbGitPins $Pins 'PICO_SDK'
    $tag = $script:SbPin['PICO_SDK_VERSION']
    $commit = $script:SbPin['PICO_SDK_COMMIT']
    $dir = Join-Path $SbToolsDir "pico-sdk-$tag"
    $url = $script:SbPin['PICO_SDK_GIT_URL']
    $fake = [bool]$env:SB_SETUP_FAKE_PICO_SDK_GIT_URL
    if ($fake) {
        $url = $env:SB_SETUP_FAKE_PICO_SDK_GIT_URL
    }
    if (Test-Path -LiteralPath (Join-Path $dir '.git')) {
        $null = Get-SbGitForTools
        $actual = Get-SbGitLine @('-C', $dir, 'rev-parse', 'HEAD')
        if ($actual -cne $commit) {
            if ($actual -eq '') {
                $actual = '(none)'
            }
            Stop-SbSetup 2 ("Pico SDK: $dir is at commit $actual, expected $commit. Nothing changed; move the " +
                            'folder away.')
        }
        Write-SbSay "Pico SDK $tag already in $dir"
    } elseif (Test-Path -LiteralPath $dir) {
        Stop-SbSetup 2 "Pico SDK: $dir exists and is no Git clone, nothing changed"
    } elseif ($script:SbOpt.no_download -eq '1') {
        Stop-SbSetup 2 "Pico SDK $tag is not in $dir and --no-download is set"
    } elseif ($script:SbDryRun) {
        Write-SbSay "plan: git clone --depth 1 --branch $tag $url $dir (without submodules), check commit $commit"
        return
    } else {
        $git = Get-SbGitForTools
        $part = Join-Path $SbToolsDir ".pico-sdk-$tag.part"
        $null = New-Item -ItemType Directory -Force -Path $SbToolsDir
        if (Test-Path -LiteralPath $part) {
            Remove-Item -LiteralPath $part -Recurse -Force
        }
        # Only HTTPS, a local path only for the test hook
        $protocols = @('-c', 'protocol.allow=never', '-c', 'protocol.https.allow=always')
        if ($fake) {
            $protocols += @('-c', 'protocol.file.allow=always')
        }
        Write-SbSay "Pico SDK: cloning $url ($tag) without submodules"
        $code = Invoke-SbLogged $git ($protocols + @('clone', '--quiet', '--config', 'core.longpaths=true', '--depth',
                                                    '1', '--branch', $tag, '--no-recurse-submodules', '--', $url,
                                                    $part))
        if ($code -ne 0) {
            if (Test-Path -LiteralPath $part) {
                Remove-Item -LiteralPath $part -Recurse -Force
            }
            Stop-SbSetup 2 "Pico SDK: git clone of $url ($tag) failed"
        }
        $actual = Get-SbGitLine @('-C', $part, 'rev-parse', 'HEAD')
        if ($actual -cne $commit) {
            Remove-Item -LiteralPath $part -Recurse -Force
            Stop-SbSetup 2 "Pico SDK: tag $tag of $url is commit $actual, expected $commit. Nothing kept."
        }
        Move-Item -LiteralPath $part -Destination $dir
        Write-SbSay "Pico SDK $tag in $dir, commit $commit checked"
    }
    $script:SbStateValues['tool.pico_sdk'] = $dir
    $script:SbStateValues['hash.pico_sdk'] = $commit
}

# Step 4: picotool as the Windows build of raspberrypi/pico-sdk-tools in tools\picotool-<version>\picotool\ (no host
# compiler needed). PICOTOOL_DIR is that folder, it has picotoolConfig.cmake.
function Install-SbPicotool([string]$Pins) {
    $target = Install-SbTool $Pins 'PICOTOOL' 'picotool' 'picotool' 'picotool\picotool.exe'
    $config = Join-Path $target 'picotool'
    if (-not $script:SbDryRun -and
        -not (Test-Path -LiteralPath (Join-Path $config 'picotoolConfig.cmake') -PathType Leaf)) {
        Stop-SbSetup 2 "picotool: no picotoolConfig.cmake in $config"
    }
    $script:SbStateValues['tool.picotool_dir'] = $config
    $script:SbStateValues['hash.picotool'] = $script:SbPin['PICOTOOL_WINDOWS_X86_64_SHA256']
}

# <text> as a JSON string
function ConvertTo-SbJsonString([string]$Text) {
    return (ConvertTo-Json -InputObject $Text -Compress)
}

# Checks the pins of VS Code (with its commit in the base URL) and of the extensions in VSCODE_EXTENSIONS: download
# pins and the extension ID VSCODE_EXT_<name>_ID. Each name in VSCODE_EXT_<name>_DEPENDS must come before <name>, so
# that no dependency comes from the Marketplace. Returns the names in the order of the installation.
function Test-SbVscodePins([string]$File) {
    Test-SbDownloadPins $File 'VSCODE'
    foreach ($key in @('VSCODE_COMMIT', 'VSCODE_EXTENSIONS')) {
        if ((Get-SbPinValue $key) -eq '') {
            Stop-SbSetup 2 "${File}: missing value for $key"
        }
    }
    if ($script:SbPin['VSCODE_COMMIT'] -cnotmatch '^[0-9a-f]{40}$') {
        Stop-SbSetup 2 "${File}: VSCODE_COMMIT is not a commit (40 lower-case hex digits)"
    }
    if (-not $script:SbPin['VSCODE_BASE_URL'].Contains($script:SbPin['VSCODE_COMMIT'])) {
        Stop-SbSetup 2 "${File}: VSCODE_BASE_URL does not contain VSCODE_COMMIT"
    }
    $names = @($script:SbPin['VSCODE_EXTENSIONS'] -split ' ' | Where-Object { $_ -ne '' })
    $before = @()
    foreach ($name in $names) {
        if ($name -cnotmatch '^[A-Z0-9_]+$') {
            Stop-SbSetup 2 "${File}: VSCODE_EXTENSIONS: '$name' is not a name of A-Z, 0-9 and _"
        }
        Test-SbDownloadPins $File "VSCODE_EXT_$name"
        if ((Get-SbPinValue "VSCODE_EXT_${name}_ID") -cnotmatch '^[A-Za-z0-9-]+\.[A-Za-z0-9-]+$') {
            Stop-SbSetup 2 "${File}: VSCODE_EXT_${name}_ID is not an extension ID (<publisher>.<name>)"
        }
        foreach ($need in @((Get-SbPinValue "VSCODE_EXT_${name}_DEPENDS") -split ' ' | Where-Object { $_ -ne '' })) {
            if ($need -cnotin $before) {
                Stop-SbSetup 2 "${File}: VSCODE_EXT_${name}_DEPENDS: $need must come before $name in VSCODE_EXTENSIONS"
            }
        }
        $before += $name
    }
    return $names
}

# Step 5 (VS Code): settings.json of the portable VS Code in <target>, written only if it is missing. No updates, no
# telemetry; no kit scan of CMake Tools, the presets need no kits. No recommendations: for C++ files VS Code offers the
# C/C++ Extension Pack, one click installs extensions that are not pinned. The C/C++ extension keeps its IntelliSense
# cache and the browse database of each folder in data\; no chat and AI features, so VS Code starts no Copilot
# runtime. The values are in the format of VS Code 1.148, which would otherwise rewrite them at the first start.
function Write-SbVscodeSettings([string]$Target) {
    $cpptools = Join-Path $Target 'data\cpptools'
    $values = [ordered]@{
        'update.mode' = '"none"'
        'extensions.autoUpdate' = '"off"'
        'extensions.autoCheckUpdates' = 'false'
        'extensions.ignoreRecommendations' = 'true'
        'telemetry.telemetryLevel' = '"off"'
        'cmake.enableAutomaticKitScan' = 'false'
        'C_Cpp.intelliSenseCachePath' = (ConvertTo-SbJsonString $cpptools)
        'C_Cpp.default.browse.databaseFilename' = (ConvertTo-SbJsonString (
            Join-Path $cpptools 'browse\${workspaceFolderBasename}.browse.vc.db'))
        'chat.disableAIFeatures' = 'true'
    }
    $settings = Join-Path $Target 'data\user-data\User\settings.json'
    if (-not (Test-Path -LiteralPath $settings -PathType Leaf)) {
        $lines = @($values.Keys | ForEach-Object { "    `"$_`": $($values[$_])" })
        $text = "{`n" + ($lines -join ",`n") + "`n}`n"
        [System.IO.File]::WriteAllText($settings, $text, $SbUtf8)
        $script:SbStateValues['ide.settings_missing'] = ''
        return
    }
    # The file is the developer's now and stays as it is; only the keys of the setup that it lacks are named
    $text = [System.IO.File]::ReadAllText($settings)
    $missing = @($values.Keys | Where-Object { -not $text.Contains("`"$_`"") })
    $script:SbStateValues['ide.settings_missing'] = $missing -join ', '
    if ($missing.Count -gt 0) {
        Write-SbWarn ("the existing $settings lacks $($missing -join ', '); delete it and run the setup again with " +
                      '--restart to get them')
    } else {
        Write-SbSay 'existing settings.json kept, it has all keys of the setup'
    }
}

# Step 5 (VS Code): the pinned ZIP in tools\vscode-<version>\ in portable mode (its folder data\ keeps settings,
# extensions and temporary files in the setup folder, nothing goes to %APPDATA% or %USERPROFILE%\.vscode) and the
# pinned extensions from their VSIX files, dependencies first. Without a pin nothing comes from the Marketplace: the
# dependencies are installed before, and the settings switch updates off.
function Install-SbVscode([string]$Pins) {
    $names = @(Test-SbVscodePins $Pins)
    $version = $script:SbPin['VSCODE_VERSION']
    $target = Join-Path $SbToolsDir "vscode-$version"
    $file = $script:SbPin['VSCODE_WINDOWS_X86_64_FILE']
    $sha256 = $script:SbPin['VSCODE_WINDOWS_X86_64_SHA256']
    $url = "$(Get-SbBaseUrl 'VSCODE')/$file"
    $extBase = $env:SB_SETUP_FAKE_VSCODE_EXT_BASE_URL
    if ($script:SbDryRun) {
        Write-SbSay ("plan: download $url (SHA-256 $sha256) and extract it to $target, portable mode (data\ in " +
                     'that folder)')
        foreach ($name in $names) {
            Write-SbSay ("plan: code --install-extension $($script:SbPin["VSCODE_EXT_${name}_WINDOWS_X86_64_FILE"]) " +
                         "($($script:SbPin["VSCODE_EXT_${name}_ID"]) $($script:SbPin["VSCODE_EXT_${name}_VERSION"]), " +
                         'SHA-256 checked)')
        }
        return
    }
    $code = Join-Path $target 'bin\code.cmd'
    if (Test-Path -LiteralPath $code -PathType Leaf) {
        Write-SbSay "VS Code $version already in $target"
    } elseif ($script:SbOpt.no_download -eq '1') {
        Stop-SbSetup 2 "VS Code $version is not in $target and --no-download is set"
    } else {
        Save-SbDownload $url $file $sha256 ([bool]$env:SB_SETUP_FAKE_VSCODE_BASE_URL)
        Expand-SbTool $file 'bin\code.cmd' $target
        # The archive is not needed again: the next run finds VS Code in tools\
        Remove-Item -LiteralPath (Join-Path $SbDownloads $file) -Force
        Write-SbSay "VS Code $version extracted to $target, downloads\$file removed"
    }
    # Portable mode: VS Code takes data\ next to Code.exe for everything it would write to the user profile, and
    # data\tmp instead of TEMP
    foreach ($dir in @('data\extensions', 'data\user-data\User', 'data\tmp', 'data\cpptools\browse')) {
        $null = New-Item -ItemType Directory -Force -Path (Join-Path $target $dir)
    }
    Write-SbVscodeSettings $target
    $installed = @(Get-SbLines $code @('--list-extensions', '--show-versions'))
    foreach ($name in $names) {
        $id = $script:SbPin["VSCODE_EXT_${name}_ID"]
        $extVersion = $script:SbPin["VSCODE_EXT_${name}_VERSION"]
        if ($installed -contains "$id@$extVersion") {
            Write-SbSay "extension $id $extVersion already installed"
            continue
        }
        $extFile = $script:SbPin["VSCODE_EXT_${name}_WINDOWS_X86_64_FILE"]
        $extUrl = "$($script:SbPin["VSCODE_EXT_${name}_BASE_URL"])/$extFile"
        if ($extBase) {
            $extUrl = "$extBase/$extFile"
        }
        Save-SbDownload $extUrl $extFile $script:SbPin["VSCODE_EXT_${name}_WINDOWS_X86_64_SHA256"] ([bool]$extBase)
        if ((Invoke-SbLogged $code @('--install-extension', (Join-Path $SbDownloads $extFile))) -ne 0) {
            Stop-SbSetup 2 "VS Code: installing the extension $id $extVersion failed, see setup.log"
        }
        Write-SbSay "extension $id $extVersion installed"
    }
    $script:SbStateValues['tool.vscode'] = $target
}

# Step 5 (CLion): the pinned ZIP in tools\clion-<version>\. The license is up to the developer; nothing is written to
# .idea\ in the repositories, CLion takes the CMake presets of a project.
function Install-SbClion([string]$Pins) {
    Test-SbDownloadPins $Pins 'CLION'
    $version = $script:SbPin['CLION_VERSION']
    $target = Join-Path $SbToolsDir "clion-$version"
    $file = $script:SbPin['CLION_WINDOWS_X86_64_FILE']
    $sha256 = $script:SbPin['CLION_WINDOWS_X86_64_SHA256']
    $url = "$(Get-SbBaseUrl 'CLION')/$file"
    if ($script:SbDryRun) {
        Write-SbSay "plan: download $url (SHA-256 $sha256) and extract it to $target"
        return
    }
    if (Test-Path -LiteralPath (Join-Path $target 'bin\clion64.exe') -PathType Leaf) {
        Write-SbSay "CLion $version already in $target"
    } elseif ($script:SbOpt.no_download -eq '1') {
        Stop-SbSetup 2 "CLion $version is not in $target and --no-download is set"
    } else {
        Save-SbDownload $url $file $sha256 ([bool]$env:SB_SETUP_FAKE_CLION_BASE_URL)
        Expand-SbTool $file 'bin\clion64.exe' $target
        Remove-Item -LiteralPath (Join-Path $SbDownloads $file) -Force
        Write-SbSay "CLion $version extracted to $target, downloads\$file removed"
    }
    $script:SbStateValues['tool.clion'] = $target
}

# Checks the Windows pins of the MCUXpresso IDE: version, file name with the version, SHA-256 and size in bytes. There
# is no URL: the download needs an NXP account.
function Test-SbMcuxPins([string]$File) {
    foreach ($key in @('MCUXPRESSO_VERSION', 'MCUXPRESSO_WINDOWS_X86_64_FILE', 'MCUXPRESSO_WINDOWS_X86_64_SHA256',
                       'MCUXPRESSO_WINDOWS_X86_64_SIZE')) {
        if ((Get-SbPinValue $key) -eq '') {
            Stop-SbSetup 2 "${File}: missing value for $key"
        }
    }
    $version = $script:SbPin['MCUXPRESSO_VERSION']
    if ($version -cnotmatch '^[0-9]+(\.[0-9]+)+$') {
        Stop-SbSetup 2 "${File}: MCUXPRESSO_VERSION is not a version of digits and dots"
    }
    $name = $script:SbPin['MCUXPRESSO_WINDOWS_X86_64_FILE']
    if (-not $name.Contains($version) -or $name -match '[/\\]') {
        Stop-SbSetup 2 "${File}: MCUXPRESSO_WINDOWS_X86_64_FILE is not a file name with the version $version"
    }
    if ($script:SbPin['MCUXPRESSO_WINDOWS_X86_64_SHA256'] -cnotmatch '^[0-9a-f]{64}$') {
        Stop-SbSetup 2 "${File}: MCUXPRESSO_WINDOWS_X86_64_SHA256 is not a SHA-256 (64 lower-case hex digits)"
    }
    if ($script:SbPin['MCUXPRESSO_WINDOWS_X86_64_SIZE'] -cnotmatch '^[1-9][0-9]*$') {
        Stop-SbSetup 2 "${File}: MCUXPRESSO_WINDOWS_X86_64_SIZE is not a size in bytes"
    }
}

# Version of the MCUXpresso IDE in <dir> as <major>.<minor>.<build>, empty if it is not known. NXP writes it to
# about.mappings in the product plugin ide\plugins\com.nxp.mcuxpresso.ide_<version>.jar ("MCUXpresso IDE v25.6
# [Build 136] [2025-06-27]"); the folder name is not taken, the developer may choose another one in the installer.
function Get-SbMcuxVersion([string]$Dir) {
    $plugins = Join-Path $Dir 'ide\plugins'
    if (-not (Test-Path -LiteralPath $plugins -PathType Container)) {
        return ''
    }
    foreach ($jar in @(Get-ChildItem -LiteralPath $plugins -Filter 'com.nxp.mcuxpresso.ide_*.jar' -File)) {
        try {
            $zip = [System.IO.Compression.ZipFile]::OpenRead($jar.FullName)
            try {
                $entry = $zip.GetEntry('about.mappings')
                if ($null -eq $entry) {
                    continue
                }
                $reader = [System.IO.StreamReader]::new($entry.Open())
                try {
                    $text = $reader.ReadToEnd()
                } finally {
                    $reader.Dispose()
                }
            } finally {
                $zip.Dispose()
            }
        } catch {
            Write-SbLog "${jar}: $_"
            continue
        }
        if ($text -match 'MCUXpresso IDE v([0-9]+)\.([0-9]+)[^ ]* \[Build ([0-9]+)\]') {
            return "$($Matches[1]).$($Matches[2]).$($Matches[3])"
        }
    }
    return ''
}

# Step 5 (MCUXpresso): waits until the developer has put <file> into downloads\; Enter looks again, q or no input
# stops (the next run continues here)
function Wait-SbMcuxFile([string]$File) {
    $path = Join-Path $SbDownloads $File
    $null = New-Item -ItemType Directory -Force -Path $SbDownloads
    if (Test-Path -LiteralPath $path -PathType Leaf) {
        return
    }
    # --yes takes Enter for each question: waiting would never end (Test-SbMcuxNotYes stops before already)
    if ($script:SbYes) {
        Stop-SbSetup 2 "downloads\$File is missing, the setup does not wait for it with --yes"
    }
    Write-SbSay 'the MCUXpresso IDE needs an NXP account for the download, the setup cannot fetch it:'
    Write-SbSay "  1. sign in at $SbMcuxPage and open the downloads of the IDE"
    Write-SbSay "  2. download exactly $File (Windows)"
    Write-SbSay "  3. put it into $SbDownloads"
    while (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        Read-SbAnswer 'Press Enter when the file is there, q stops' ''
        if ($script:SbAnswerEof -or $script:SbAnswer -eq 'q') {
            Stop-SbSetup 2 ("stopped while waiting for downloads\$File; put it there and continue with: " +
                            'selfbus-setup.cmd --resume')
        }
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
            Write-SbSay "$path not found yet"
        }
    }
}

# Step 5 (MCUXpresso): size, then SHA-256 of downloads\<file> against the pins; a wrong file stops before anything
# runs. A link (symbolic link, junction) is refused: its target could change after the check.
function Test-SbMcuxFile([string]$File) {
    $path = Join-Path $SbDownloads $File
    $item = Get-Item -LiteralPath $path -Force
    if ($item.Attributes -band [System.IO.FileAttributes]::ReparsePoint) {
        Stop-SbSetup 2 "downloads\$File is a link; copy the file itself into $SbDownloads and start the script again"
    }
    $size = $script:SbPin['MCUXPRESSO_WINDOWS_X86_64_SIZE']
    if ([string]$item.Length -cne $size) {
        Stop-SbSetup 2 ("downloads\$File has $($item.Length) bytes, expected $size (download not complete or " +
                        'another file). Nothing run; replace it with the file from NXP and start the script again')
    }
    $sha256 = $script:SbPin['MCUXPRESSO_WINDOWS_X86_64_SHA256']
    $actual = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -cne $sha256) {
        Stop-SbSetup 2 ("SHA-256 of downloads\$File is $actual, expected $sha256. Nothing run; replace it with the " +
                        'file from NXP and start the script again')
    }
    Write-SbSay "downloads\${File}: size and SHA-256 match the pins"
}

# Runs <file> with administrator rights: Windows asks with UAC, the installer gets no arguments and no input; returns
# its exit code. The test hook runs its stub with the path of <file> instead.
function Start-SbElevated([string]$File) {
    if ($env:SB_SETUP_FAKE_RUNAS) {
        return (Invoke-SbLogged $env:SB_SETUP_FAKE_RUNAS @($File))
    }
    try {
        $process = Start-Process -FilePath $File -WorkingDirectory $SbDownloads -Verb RunAs -Wait -PassThru
    } catch {
        Write-SbLog "$_"
        Stop-SbSetup 2 ('the installer did not start: the administrator rights were not granted (UAC) or Windows ' +
                        'refused it, see setup.log; nothing installed. Start the script again to try once more')
    }
    return $process.ExitCode
}

# Step 5 (MCUXpresso): after one question, the checked installer of NXP runs with administrator rights (UAC). The
# developer accepts the license in its window, the setup sends no input and chooses no option.
function Install-SbMcux([string]$File, [string]$Dir) {
    $path = Join-Path $SbDownloads $File
    Write-SbSay "to install the MCUXpresso IDE to $Dir the setup runs the installer of NXP with administrator rights:"
    Write-SbSay "  $path"
    Write-SbSay ('Windows asks for the administrator rights (UAC); the installer then shows its license in its ' +
                 'window: read it and accept it yourself, the setup sends no input. Keep its folder ' +
                 "$Dir, the setup only takes that one.")
    Write-SbSay ("NXP's installer may also install LinkServer, the MCU-Link installer, LPCScrypt and the USB drivers " +
                 'of the NXP and SEGGER debug probes; see the README.')
    if (-not (Confirm-SbQuestion 'Run the installer now (administrator rights)?' 'n')) {
        Stop-SbSetup 2 ('MCUXpresso IDE not installed: run the installer yourself or answer y, then start the script ' +
                        'again')
    }
    # The file may have changed while the question waited: check it again right before it runs
    Test-SbMcuxFile $File
    Write-SbLog "> $path with administrator rights (the installer has its own window)"
    $code = Start-SbElevated $path
    Write-SbLog "the installer ended with $code"
    if (-not (Test-Path -LiteralPath (Join-Path $Dir 'ide\mcuxpressoidec.exe') -PathType Leaf)) {
        Stop-SbSetup 2 ("the installer ended with $code, but $Dir\ide\mcuxpressoidec.exe is missing (license not " +
                        'accepted, installation failed or another folder chosen); start the script again to try once ' +
                        'more')
    }
}

# Step 5 (MCUXpresso): the pinned installer of NXP; nothing is installed if the IDE of the pinned version is in
# C:\nxp\MCUXpressoIDE_<version> already
function Install-SbMcuxIde([string]$Pins) {
    Test-SbMcuxPins $Pins
    $version = $script:SbPin['MCUXPRESSO_VERSION']
    $file = $script:SbPin['MCUXPRESSO_WINDOWS_X86_64_FILE']
    $dir = Get-SbMcuxDir $version
    if ($script:SbDryRun) {
        if (Test-Path -LiteralPath $dir) {
            Write-SbSay "plan: MCUXpresso IDE $version already in $dir, nothing to install"
        } else {
            Write-SbSay ("plan: wait for downloads\$file (download with an NXP account), check its size " +
                         "$($script:SbPin['MCUXPRESSO_WINDOWS_X86_64_SIZE']) and SHA-256 " +
                         "$($script:SbPin['MCUXPRESSO_WINDOWS_X86_64_SHA256'])")
            Write-SbSay ("plan: after a question run $file with administrator rights (UAC), the license in its " +
                         "window; NXP installs to $dir")
        }
        return
    }
    if (Test-Path -LiteralPath $dir) {
        Write-SbSay "MCUXpresso IDE $version already in $dir, nothing installed"
        if ((Get-SbStateValue 'mcuxpresso.installed') -eq '') {
            $script:SbStateValues['mcuxpresso.installed'] = 'before this setup'
        }
    } else {
        Wait-SbMcuxFile $file
        Test-SbMcuxFile $file
        Install-SbMcux $file $dir
        $script:SbStateValues['mcuxpresso.installed'] = 'by this setup'
        Write-SbSay "MCUXpresso IDE $version installed to $dir"
    }
    if (-not (Test-Path -LiteralPath (Join-Path $dir 'ide\mcuxpressoidec.exe') -PathType Leaf)) {
        Stop-SbSetup 2 ("$dir has no ide\mcuxpressoidec.exe; remove the MCUXpresso IDE in the Windows settings " +
                        '(Apps) and start the script again')
    }
    $found = Get-SbMcuxVersion $dir
    if ($found -cne $version) {
        if ($found -eq '') {
            $found = 'unknown'
        }
        Stop-SbSetup 2 ("$dir holds the MCUXpresso IDE $found, expected $version; nothing changed. Remove it in the " +
                        'Windows settings (Apps) and start the script again')
    }
    Write-SbSay "MCUXpresso IDE $found in $dir (version of ide\plugins\com.nxp.mcuxpresso.ide_*.jar)"
    $script:SbStateValues['tool.mcuxpresso'] = $dir
    $script:SbStateValues['ide.version'] = "MCUXpresso IDE $found"
}

# The projects of the MCUXpresso workspace, folders in the clones: sblib, CMSIS and logging of the library, out8-bcu1
# of the apps
function Get-SbMcuxProjects {
    $lib = Get-SbLibDir
    return @((Join-Path $lib 'sblib'), (Join-Path $lib 'vendor\CMSIS_CORE_LPC11xx'), (Join-Path $lib 'logging'),
             (Join-Path $SbAppsDir 'actuators\outputs\out8-bcu1'))
}

# Name of the Eclipse project in <dir>: the first <name> of <dir>\.project
function Get-SbEclipseName([string]$Dir) {
    foreach ($line in [System.IO.File]::ReadAllLines((Join-Path $Dir '.project'))) {
        if ($line -match '<name>([^<]+)</name>') {
            return $Matches[1]
        }
    }
    return ''
}

# Runs <exe> with <arguments> and a time limit of <seconds>; its output goes to the console (not with -Quiet) and to
# the log and its lines to SbTimedLines. Returns its exit code, 124 when it hit the time limit (it is ended with all its
# child processes then), 127 when it does not start. It gets no input.
function Invoke-SbTimed([string]$Exe, [string[]]$Arguments, [int]$Seconds, [switch]$Quiet) {
    $script:SbTimedLines = [System.Collections.Generic.List[string]]::new()
    Write-SbLog "> $Exe $($Arguments -join ' ') (time limit $Seconds s)"
    $psi = [System.Diagnostics.ProcessStartInfo]::new($Exe)
    foreach ($arg in $Arguments) {
        $psi.ArgumentList.Add($arg)
    }
    $psi.UseShellExecute = $false
    $psi.RedirectStandardInput = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    try {
        $process = [System.Diagnostics.Process]::Start($psi)
    } catch {
        Write-SbLog "$_"
        [Console]::Out.WriteLine("$_")
        return 127
    }
    $process.StandardInput.Close()
    $readers = @($process.StandardOutput, $process.StandardError)
    $tasks = @($readers[0].ReadLineAsync(), $readers[1].ReadLineAsync())
    $deadline = [DateTime]::UtcNow.AddSeconds($Seconds)
    $timedOut = $false
    while ($null -ne $tasks[0] -or $null -ne $tasks[1]) {
        $open = [System.Threading.Tasks.Task[]]@($tasks | Where-Object { $null -ne $_ })
        $null = [System.Threading.Tasks.Task]::WaitAny($open, 500)
        for ($i = 0; $i -lt 2; $i++) {
            if ($null -eq $tasks[$i] -or -not $tasks[$i].IsCompleted) {
                continue
            }
            $line = $tasks[$i].Result
            if ($null -eq $line) {
                $tasks[$i] = $null
                continue
            }
            if (-not $Quiet) {
                [Console]::Out.WriteLine($line)
            }
            Write-SbLog $line
            $script:SbTimedLines.Add($line)
            $tasks[$i] = $readers[$i].ReadLineAsync()
        }
        if ([DateTime]::UtcNow -gt $deadline) {
            if ($timedOut) {
                # A process that is gone may leave its output open in a child that could not be ended
                break
            }
            $timedOut = $true
            $deadline = [DateTime]::UtcNow.AddSeconds(10)
            try {
                $process.Kill($true)
            } catch {
                Write-SbLog "$_"
            }
        }
    }
    $process.WaitForExit()
    if ($timedOut) {
        Write-SbLog "hit the time limit of $Seconds s, ended"
        return 124
    }
    if ($process.ExitCode -eq $SbCtrlCExit) {
        Stop-SbInterrupted
    }
    return $process.ExitCode
}

# How a headless run with the exit code <code> ended; Invoke-SbTimed returns 124 when the time limit of <seconds> is hit
function Get-SbHeadlessEnd([int]$Code, [int]$Seconds) {
    if ($Code -eq 124) {
        return "hit the time limit of $Seconds s"
    }
    return "ended with the exit code $Code"
}

# Time limit of a headless run: <seconds>, or the one of the test hook
function Get-SbMcuxTimeout([int]$Seconds) {
    if ($env:SB_SETUP_FAKE_MCUXPRESSO_TIMEOUT) {
        return [int]$env:SB_SETUP_FAKE_MCUXPRESSO_TIMEOUT
    }
    return $Seconds
}

# Runs the IDE headless with the workspace and <arguments> (time limit <seconds>); ide\mcuxpressoidec.exe is the
# console program of the IDE, it opens no window. Returns the exit code as Invoke-SbTimed.
function Invoke-SbMcuxHeadless([int]$Seconds, [string[]]$Arguments) {
    $exe = Get-SbProgram (Join-Path (Get-SbStateValue 'tool.mcuxpresso') 'ide\mcuxpressoidec.exe') `
                         'SB_SETUP_FAKE_MCUXPRESSO_PROGRAM'
    return (Invoke-SbTimed $exe (@('-nosplash', '--launcher.suppressErrors', '-application',
                                   'org.eclipse.cdt.managedbuilder.core.headlessbuild', '-data',
                                   (Join-Path $SbRoot 'workspace\mcuxpresso-ws')) + $Arguments) $Seconds)
}

# The .cproject of a project of the workspace, relative to its repository (the library or the apps), for messages
function Get-SbMcuxRewriteName([string]$File) {
    $lib = Get-SbLibDir
    if ($File.StartsWith("$lib\", [StringComparison]::OrdinalIgnoreCase)) {
        return [System.IO.Path]::GetRelativePath($lib, $File).Replace('\', '/')
    }
    return [System.IO.Path]::GetRelativePath($SbAppsDir, $File).Replace('\', '/')
}

# Before a headless run: SbMcuxClean gets the .cproject of each project of the workspace that has no changes (git
# diff against HEAD). The IDE rewrites all of them whenever it ends (import, headless build, closing its window: only
# formatting); a file with changes of the developer is not reset. SbMcuxOwn gets those files as <repository>:<path>,
# the repository is lib or apps (for the list of 7j).
function Save-SbMcuxClean {
    $git = Get-SbGitForTools
    $lib = Get-SbLibDir
    $script:SbMcuxClean = [System.Collections.Generic.List[string]]::new()
    $script:SbMcuxOwn = [System.Collections.Generic.List[string]]::new()
    foreach ($project in Get-SbMcuxProjects) {
        $file = Join-Path $project '.cproject'
        & $git -C $project diff --quiet HEAD -- .cproject
        if ($LASTEXITCODE -eq 0) {
            $script:SbMcuxClean.Add($file)
            continue
        }
        Write-SbWarn "$(Get-SbMcuxRewriteName $file) has changes of your own; the setup does not reset it"
        if ($file.StartsWith("$lib\", [StringComparison]::OrdinalIgnoreCase)) {
            $script:SbMcuxOwn.Add("lib:$(Get-SbMcuxRewriteName $file)")
        } else {
            $script:SbMcuxOwn.Add("apps:$(Get-SbMcuxRewriteName $file)")
        }
    }
}

# After a headless run: resets the files of SbMcuxClean that the IDE changed with git checkout; <what> names the run
# in the messages (import, build)
function Reset-SbMcuxRewrites([string]$What) {
    $git = Get-SbGitForTools
    foreach ($file in $script:SbMcuxClean) {
        $dir = Split-Path -Parent $file
        & $git -C $dir diff --quiet HEAD -- .cproject
        if ($LASTEXITCODE -eq 0) {
            continue
        }
        if ((Invoke-SbLogged $git @('-C', $dir, 'checkout', '--', '.cproject')) -ne 0) {
            Stop-SbSetup 2 "git checkout -- $file failed"
        }
        Write-SbSay "reset the $What change of $(Get-SbMcuxRewriteName $file)"
    }
}

# <path> for a starter in workspace\: in the setup folder as %~dp0..\<relative path>, otherwise (another drive) as it
# is; quoted
function Get-SbStarterTarget([string]$Path) {
    $relative = [System.IO.Path]::GetRelativePath($SbRoot, $Path)
    if ([System.IO.Path]::IsPathRooted($relative)) {
        if ($Path -match '[^\x20-\x7e]') {
            Write-SbWarn "$Path has characters that a .cmd file cannot hold; start it from the Start menu instead"
        }
        return "`"$Path`""
    }
    return '"%~dp0..\' + $relative + '"'
}

# Step 5 (MCUXpresso): workspace\mcuxpresso-ws\ with the projects of the clones, imported headless without a copy; a
# project that is in the workspace already is not imported again. Afterwards the .cproject files that the IDE rewrote
# are reset with git checkout, but only those that had no changes before. workspace\mcuxpresso.cmd starts the IDE with
# this workspace.
function Write-SbMcuxWorkspace {
    $ws = Join-Path $SbRoot 'workspace\mcuxpresso-ws'
    if ($script:SbDryRun) {
        Write-SbSay ('plan: workspace\mcuxpresso-ws\: import sblib, vendor\CMSIS_CORE_LPC11xx, logging and ' +
                     'out8-bcu1 headless without a copy, reset the changes of the IDE to their .cproject files with ' +
                     'git checkout; write workspace\mcuxpresso.cmd')
        return
    }
    $null = New-Item -ItemType Directory -Force -Path $ws
    # start returns at once, so the console window of the starter closes while the IDE runs
    Write-SbStarter 'mcuxpresso.cmd' 'the MCUXpresso IDE' ('start "" ' + (Get-SbStarterTarget (
        Join-Path (Get-SbStateValue 'tool.mcuxpresso') 'ide\mcuxpressoide.exe')) + ' -data "%~dp0mcuxpresso-ws" %*')
    Write-SbSay "wrote $SbRoot\workspace\mcuxpresso.cmd"
    $imports = @()
    $names = @()
    foreach ($project in Get-SbMcuxProjects) {
        if (-not (Test-Path -LiteralPath (Join-Path $project '.project') -PathType Leaf)) {
            Stop-SbSetup 2 "$project has no .project, the MCUXpresso workspace needs it"
        }
        $name = Get-SbEclipseName $project
        if (Test-Path -LiteralPath (Join-Path $ws ".metadata\.plugins\org.eclipse.core.resources\.projects\$name")) {
            Write-SbSay "project $name is in the workspace already"
        } else {
            $imports += @('-import', $project)
            $names += $name
        }
    }
    if ($imports.Count -eq 0) {
        return
    }
    Save-SbMcuxClean
    Write-SbSay "importing $($names -join ' ') into $ws (without a copy)"
    $seconds = Get-SbMcuxTimeout $SbMcuxImportTimeout
    $code = Invoke-SbMcuxHeadless $seconds $imports
    Reset-SbMcuxRewrites 'import'
    if ($code -ne 0) {
        Stop-SbSetup 2 "the import into $ws $(Get-SbHeadlessEnd $code $seconds), see setup.log"
    }
}

# workspace\<name>: starts the IDE <what> with the tools of selfbus-env.cmd (written in step 7). <Line> is the command
# that starts it, with paths relative to the setup folder as %~dp0..\<path>, so that the file holds only ASCII
# (cmd.exe reads it in the code page of the console) and works with spaces, umlauts and ( ) & in the folder path.
function Write-SbStarter([string]$Name, [string]$What, [string]$Line) {
    $lines = @(
        '@echo off'
        "rem Starts $What with the tools of selfbus-env.cmd, written by selfbus-setup.ps1"
        'setlocal'
        'if exist "%~dp0..\selfbus-env.cmd" goto start'
        'echo selfbus-env.cmd is missing in the setup folder, run selfbus-setup.cmd to the end first 1>&2'
        'exit /b 1'
        ':start'
        'call "%~dp0..\selfbus-env.cmd"'
        $Line
    )
    [System.IO.File]::WriteAllLines((Join-Path $SbRoot "workspace\$Name"), [string[]]$lines,
                                    [System.Text.Encoding]::ASCII)
}

# <path> in the setup folder as %~dp0..\<relative path> for a starter in workspace\
function Get-SbStarterPath([string]$Path) {
    return '"%~dp0..\' + [System.IO.Path]::GetRelativePath($SbRoot, $Path) + '"'
}

# The projects of the build check; each is a folder of the VS Code workspace of its own, because CMake Tools takes
# only the root of a folder and the roots of the repositories have no CMakePresets.json
function Get-SbWorkspaceProjects {
    $projects = @(Join-Path $SbAppsDir 'actuators\outputs\out8-bcu1')
    if ($script:SbOpt.no_rp -ne '1') {
        $projects += Join-Path (Get-SbLibDir) 'examples\rp2350-smoke'
        $projects += Join-Path (Get-SbLibDir) 'examples\rp2350-knx-bcu1'
    }
    return $projects
}

# compile_commands.json of <project> from step 7: the presets write it to their binaryDir cmake-build\<preset>\;
# out8-bcu1 is built with the configure presets arm (7b) and rp2350-pico2 (7d), the examples with rp2350-pico2
function Get-SbCompileCommands([string]$Project) {
    $preset = 'rp2350-pico2'
    if ((Split-Path -Leaf $Project) -eq 'out8-bcu1' -and $script:SbOpt.no_rp -eq '1') {
        $preset = 'arm'
    }
    return (Join-Path $Project "cmake-build\$preset\compile_commands.json")
}

# <value> as JSON with an indent of 4 spaces, as the files of VS Code are written
function ConvertTo-SbJson($Value) {
    $json = ConvertTo-Json -InputObject $Value -Depth 10
    return ([regex]::Replace($json, '(?m)^( +)', { param($m) ' ' * ($m.Groups[1].Value.Length * 2) }) + "`n")
}

# A task of tasks.json: <label> <command> <arguments>, run without a shell
function New-SbTask([string]$Label, [string]$Command, [string[]]$Arguments) {
    return [ordered]@{
        label = $Label; type = 'process'; command = $Command; args = [object[]]$Arguments; problemMatcher = @()
    }
}

# Step 5: workspace\ in the setup folder, not in the repositories, with the starter code.cmd or clion.cmd that loads
# selfbus-env.cmd and starts the IDE. For VS Code also selfbus.code-workspace with the projects of the build check, the
# library and the apps (code completion from the compile_commands.json of step 7), and workspace\.vscode\ with the
# flash tasks and the debug configuration of Cortex-Debug. picotool flashes over USB in BOOTSEL mode, OpenOCD over the
# probe; the ELF is the launch target of CMake Tools. JSON without comments, paths escaped by ConvertTo-Json.
function Write-SbWorkspace([string]$Ide) {
    $ws = Join-Path $SbRoot 'workspace'
    if ($script:SbDryRun) {
        if ($Ide -eq 'vscode') {
            Write-SbSay "plan: write $ws\code.cmd, selfbus.code-workspace, .vscode\tasks.json and .vscode\launch.json"
        } else {
            Write-SbSay "plan: write $ws\clion.cmd"
        }
        return
    }
    $null = New-Item -ItemType Directory -Force -Path $ws
    if ($Ide -eq 'clion') {
        # start returns at once, so the console window of the starter closes while CLion runs
        Write-SbStarter 'clion.cmd' 'CLion' ('start "" ' + (Get-SbStarterPath (
            Join-Path (Get-SbStateValue 'tool.clion') 'bin\clion64.exe')) + ' %*')
        Write-SbSay "wrote $ws\clion.cmd"
        return
    }
    $null = New-Item -ItemType Directory -Force -Path (Join-Path $ws '.vscode')
    # code.cmd of VS Code starts the window and returns, so does the starter
    Write-SbStarter 'code.cmd' 'VS Code' ('call ' + (Get-SbStarterPath (
        Join-Path (Get-SbStateValue 'tool.vscode') 'bin\code.cmd')) + ' "%~dp0selfbus.code-workspace" %*')
    $lib = Get-SbLibDir
    $gdb = Get-SbGdbPath
    $openocd = Get-SbStateValue 'tool.openocd'
    if ($openocd -eq '') {
        $openocd = Join-Path $SbToolsDir "openocd-$(Get-SbPinValue 'OPENOCD_VERSION')"
    }
    $openocdExe = Join-Path $openocd 'bin\openocd.exe'
    $scripts = Join-Path $openocd 'openocd\scripts'
    $picotoolDir = Get-SbStateValue 'tool.picotool_dir'
    if ($picotoolDir -eq '') {
        $picotoolDir = Join-Path $SbToolsDir "picotool-$(Get-SbPinValue 'PICOTOOL_VERSION')\picotool"
    }
    $cfg = Join-Path $lib 'openocd\sbdap_pico2.cfg'
    $elf = '${command:cmake.launchTargetPath}'
    $folders = @()
    $commands = @()
    foreach ($project in Get-SbWorkspaceProjects) {
        if (Test-Path -LiteralPath (Join-Path $project 'CMakePresets.json') -PathType Leaf) {
            $folders += [ordered]@{ name = (Split-Path -Leaf $project); path = $project }
            $commands += Get-SbCompileCommands $project
        } else {
            Write-SbWarn "$project has no CMakePresets.json, it is not a folder of the workspace"
        }
    }
    $folders += [ordered]@{ name = 'software-arm-lib'; path = $lib }
    $folders += [ordered]@{ name = 'software-arm-incubation'; path = $SbAppsDir }
    $folders += [ordered]@{ name = 'selfbus-setup'; path = '.' }
    $cmake = Get-SbStateValue 'tool.cmake'
    if ($cmake -eq '') {
        $cmake = 'cmake'
    }
    # "auto" takes the presets in each folder that has a CMakePresets.json; the other folders have no CMakeLists.txt
    # either, CMake Tools leaves them alone. CMake Tools keeps the chosen configure preset only in the state of VS Code,
    # no setting selects one; configuring on open would ask for a preset in each project at the same time. So it
    # configures only when asked, and C/C++ takes the compile_commands.json of the presets built in step 7 (a list is
    # allowed in the workspace). The library is a folder of its own next to the apps.
    $workspace = [ordered]@{
        folders = [object[]]$folders
        settings = [ordered]@{
            'cmake.useCMakePresets' = 'auto'
            'cmake.ignoreCMakeListsMissing' = $true
            'cmake.configureOnOpen' = $false
            'cmake.exportCompileCommandsFile' = $true
            'cmake.cmakePath' = $cmake
            'C_Cpp.default.compileCommands' = [object[]]$commands
        }
    }
    [System.IO.File]::WriteAllText((Join-Path $ws 'selfbus.code-workspace'), (ConvertTo-SbJson $workspace), $SbUtf8)
    $tasks = @()
    $configurations = @()
    if ($script:SbOpt.no_rp -ne '1') {
        $tasks += New-SbTask 'RP2350: flash over USB (BOOTSEL, picotool load -x)' (
            Join-Path $picotoolDir 'picotool.exe') @('load', '-x', $elf)
        if ($script:SbOpt.no_debug -ne '1') {
            # Braces keep an ELF path with spaces and backslashes together for the Tcl of OpenOCD
            $tasks += New-SbTask 'RP2350: flash over the probe (OpenOCD program)' $openocdExe @(
                '-s', $scripts, '-f', $cfg, '-c', "program {$elf} verify reset exit")
            $configurations += [ordered]@{
                name = 'RP2350: debug over the probe (Cortex-Debug, OpenOCD)'
                type = 'cortex-debug'
                request = 'launch'
                servertype = 'openocd'
                cwd = $lib
                executable = $elf
                serverpath = $openocdExe
                searchDir = [object[]]@($scripts)
                configFiles = [object[]]@($cfg)
                gdbPath = $gdb
                armToolchainPath = (Split-Path -Parent $gdb)
                runToEntryPoint = 'main'
            }
        }
    }
    [System.IO.File]::WriteAllText((Join-Path $ws '.vscode\tasks.json'),
                                   (ConvertTo-SbJson ([ordered]@{ version = '2.0.0'; tasks = [object[]]$tasks })),
                                   $SbUtf8)
    [System.IO.File]::WriteAllText((Join-Path $ws '.vscode\launch.json'), (ConvertTo-SbJson ([ordered]@{
        version = '0.2.0'; configurations = [object[]]$configurations })), $SbUtf8)
    Write-SbSay "wrote $ws\code.cmd, selfbus.code-workspace, .vscode\tasks.json and .vscode\launch.json"
}

# Step 5: IDE, from --ide or asked; Enter and --yes take vscode
function Invoke-SbStep5 {
    if ($script:SbOpt.ide -eq '') {
        Read-SbAnswer "IDE ($($SbIdes -join ' '))" $SbDefaultIde
        Test-SbIdeChoice $script:SbAnswer
        $script:SbOpt.ide = $script:SbAnswer
        # Step 0 counted the default; an IDE that needs more is checked again before its download
        if ($SbMinFreeGb[$script:SbOpt.ide] -gt $SbMinFreeGb[$SbDefaultIde]) {
            Test-SbFreeSpace $script:SbOpt.ide
        }
        if ($script:SbOpt.ide -eq 'mcuxpresso') {
            Test-SbMcuxSpace
        }
    }
    # A run that stops in this step (MCUXpresso waits for its download) continues with this IDE
    Save-SbState
    $ide = $script:SbOpt.ide
    if ($ide -eq 'none') {
        Write-SbSay ('IDE: none (--ide none); use selfbus-env.ps1 or selfbus-env.cmd with CMake and an editor of ' +
                     'your choice')
        return
    }
    $pins = Join-Path (Get-SbLibDir) 'script\tool-pins.txt'
    if (-not (Test-Path -LiteralPath $pins -PathType Leaf)) {
        if ($script:SbDryRun -and $ide -eq 'mcuxpresso') {
            Write-SbSay ('plan: MCUXpresso IDE: file name, size and SHA-256 come from script/tool-pins.txt of the ' +
                         'library, which is cloned in step 3 (not yet); then wait for the download in downloads\, ' +
                         'check it, run the installer with administrator rights after a question and import the ' +
                         'projects into workspace\mcuxpresso-ws\')
            return
        } elseif ($script:SbDryRun) {
            Write-SbSay "plan: set up $ide as pinned in script/tool-pins.txt of the library"
            return
        }
        Stop-SbSetup 2 "the library has no script/tool-pins.txt with the pins of $ide (--ide none skips the IDE)"
    }
    Read-SbPins $pins
    if ($ide -eq 'vscode') {
        Install-SbVscode $pins
    } elseif ($ide -eq 'clion') {
        Install-SbClion $pins
    } else {
        Install-SbMcuxIde $pins
        Write-SbMcuxWorkspace
        return
    }
    Write-SbWorkspace $ide
}

# USB devices of the probes: instance ID and service (driver) of each present device node whose ID starts with
# USB\VID_<vendor>&PID_<product> of SbProbes, also the nodes of the interfaces (&MI_<n>). Only read.
function Get-SbUsbDevices {
    if ($env:SB_SETUP_FAKE_USB_DEVICES) {
        if ($env:SB_SETUP_FAKE_USB_DEVICES -eq 'none') {
            return @()
        }
        return @([System.IO.File]::ReadAllLines($env:SB_SETUP_FAKE_USB_DEVICES) | Where-Object { $_ -ne '' } |
                 ForEach-Object {
                     $parts = $_ -split '\s+', 2
                     $service = ''
                     if ($parts.Count -gt 1) {
                         $service = $parts[1]
                     }
                     [pscustomobject]@{ Id = $parts[0]; Service = $service }
                 })
    }
    return @(Get-CimInstance -ClassName Win32_PnPEntity -Filter "PNPDeviceID LIKE 'USB%'" -ErrorAction Stop |
             ForEach-Object { [pscustomobject]@{ Id = "$($_.PNPDeviceID)"; Service = "$($_.Service)" } })
}

# Step 6b: USB access instead of the udev rule of Linux. CMSIS-DAP v2 probes report WinUSB through their Microsoft
# OS descriptors, CMSIS-DAP v1 probes are HID devices (driver HidUsb, seen with SBDAP); Windows needs no driver
# installation for either, OpenOCD takes both. Only read: a probe with WinUSB or HID, a probe with neither (warning),
# or none (hint, a probe is not needed for the setup). Never a FAIL; nothing is installed.
function Test-SbUsbAccess {
    if ($script:SbDryRun) {
        Write-SbSay 'plan: look for a plugged in probe with WinUSB or HID (only read, nothing installed)'
        return
    }
    $names = ($SbProbes | ForEach-Object { "$($_.Name) $($_.Id)" }) -join ', '
    try {
        $devices = Get-SbUsbDevices
    } catch {
        Write-SbLog "$_"
        $script:SbStateValues['usb'] = 'not checked (the device list of Windows could not be read)'
        Write-SbWarn "USB: the device list of Windows could not be read, see setup.log; not needed for the setup"
        return
    }
    $found = [System.Collections.Generic.List[string]]::new()
    foreach ($probe in $SbProbes) {
        $vidPid = $probe.Id.ToUpperInvariant().Split(':')
        $prefix = "USB\VID_$($vidPid[0])&PID_$($vidPid[1])"
        $nodes = @($devices | Where-Object {
            $_.Id.ToUpperInvariant() -eq $prefix -or $_.Id.ToUpperInvariant().StartsWith("$prefix\") -or
            $_.Id.ToUpperInvariant().StartsWith("$prefix&")
        })
        if ($nodes.Count -eq 0) {
            continue
        }
        # One node without &MI_ per plugged in probe (the composite device), the interfaces have &MI_<n>
        $count = @($nodes | Where-Object { $_.Id.ToUpperInvariant() -notmatch '&MI_' }).Count
        $what = "$($probe.Name) ($($probe.Id))"
        if ($count -gt 1) {
            $what = "$what, $count devices"
        }
        if (@($nodes | Where-Object { $_.Service -eq 'WinUSB' }).Count -gt 0) {
            $found.Add("$what with WinUSB")
            Write-SbSay "USB: $what found with WinUSB (CMSIS-DAP v2)"
        } elseif (@($nodes | Where-Object { $_.Service -eq 'HidUsb' }).Count -gt 0) {
            $found.Add("$what with HID (CMSIS-DAP v1)")
            Write-SbSay ("USB: $what found with HID (CMSIS-DAP v1), OpenOCD takes it without a driver; it has no " +
                         'WinUSB interface (CMSIS-DAP v2)')
        } else {
            $drivers = (@($nodes | ForEach-Object { $_.Service } | Where-Object { $_ -ne '' } |
                          Sort-Object -Unique) -join ', ')
            if ($drivers -eq '') {
                $drivers = 'none'
            }
            $found.Add("$what without WinUSB and HID (driver: $drivers)")
            Write-SbWarn ("USB: $what found without WinUSB and HID (driver: $drivers); OpenOCD needs WinUSB for " +
                          'CMSIS-DAP v2 or HID for v1, see the README (Windows, Zadig)')
        }
    }
    if ($found.Count -eq 0) {
        $script:SbStateValues['usb'] = "no probe plugged in ($names)"
        Write-SbSay ("USB: no probe plugged in ($names); not needed for the setup, Windows needs no driver for " +
                     'it')
    } else {
        $script:SbStateValues['usb'] = $found -join '; '
    }
}

# Path of arm-none-eabi-gdb.exe in the Arm GNU Toolchain of step 4
function Get-SbGdbPath {
    $arm = Get-SbStateValue 'tool.arm'
    if ($arm -eq '') {
        $arm = Join-Path $SbToolsDir "arm-gnu-toolchain-$(Get-SbPinValue 'ARM_GNU_VERSION')"
    }
    return (Join-Path $arm 'bin\arm-none-eabi-gdb.exe')
}

# The program that runs for <exe>: <exe>, or the stub of the test hook <hook>
function Get-SbProgram([string]$Exe, [string]$Hook) {
    $fake = [Environment]::GetEnvironmentVariable($Hook)
    if ($fake) {
        return $fake
    }
    return $Exe
}

# Step 6c and 7g: <gdb> --version; never fatal. The result is in the state value gdb.
function Test-SbGdb([string]$Gdb) {
    if (-not (Test-Path -LiteralPath $Gdb -PathType Leaf)) {
        $script:SbStateValues['gdb'] = "not found ($Gdb)"
        Write-SbWarn "GDB not found: $Gdb"
        return $false
    }
    $line = Get-SbFirstLine (Get-SbProgram $Gdb 'SB_SETUP_FAKE_GDB_PROGRAM') @('--version') -WithErrors
    if ($script:SbFirstLineCode -eq 0 -and $line -ne '') {
        $script:SbStateValues['gdb'] = $line
        Write-SbSay "GDB: $line"
        return $true
    }
    if ($line -eq '') {
        $line = "exit code $script:SbFirstLineCode"
    }
    $script:SbStateValues['gdb'] = "does not start ($line)"
    Write-SbWarn "$Gdb --version failed: $line"
    return $false
}

# Step 6a: the pinned xPack OpenOCD in tools\openocd-<version>\
function Install-SbOpenOcd([string]$Pins) {
    $target = Install-SbTool $Pins 'OPENOCD' 'OpenOCD' 'openocd' 'bin\openocd.exe'
    $script:SbStateValues['tool.openocd'] = $target
    $script:SbStateValues['hash.openocd'] = $script:SbPin['OPENOCD_WINDOWS_X86_64_SHA256']
}

# Step 6: debug tools for CMSIS-DAP probes (RP2350 and LPC11xx): OpenOCD, USB access, GDB
function Invoke-SbStep6 {
    if ($script:SbOpt.no_debug -eq '1') {
        Write-SbSay 'debug tools: skipped (--no-debug)'
        return
    }
    $pins = Join-Path (Get-SbLibDir) 'script\tool-pins.txt'
    if (Test-Path -LiteralPath $pins -PathType Leaf) {
        Read-SbPins $pins
        Install-SbOpenOcd $pins
    } elseif ($script:SbDryRun) {
        Write-SbSay 'plan: download the OpenOCD pinned in script/tool-pins.txt of the library to tools\'
    } else {
        Stop-SbSetup 2 'the library has no script/tool-pins.txt with the OpenOCD pins (--no-debug skips them)'
    }
    Test-SbUsbAccess
    $gdb = Get-SbGdbPath
    if (Test-Path -LiteralPath $gdb -PathType Leaf) {
        $null = Test-SbGdb $gdb
    } else {
        Write-SbSay 'GDB comes with the Arm GNU Toolchain of step 4, step 7 checks it'
    }
}

# A path with / instead of \, as CMake writes it
function ConvertTo-SbCmakePath([string]$Path) {
    return $Path.Replace('\', '/')
}

# Step 7 (a): build-lpc.cmake in the library. A foreign arm-none-eabi-gcc or ninja is not taken: either the copies in
# tools\ are passed, or find_program is switched off for PATH, the system paths and the CMake environment variables.
function Test-SbBuildLpc([string]$Lib, [string]$Cmake, [string]$Arm, [string]$Ninja) {
    $arguments = [System.Collections.Generic.List[string]]::new()
    if (-not (Test-Path -LiteralPath (Join-Path $Lib 'script\build-lpc.cmake') -PathType Leaf)) {
        Write-SbSay "(a) FAIL: no script/build-lpc.cmake in the library of the profile $($script:SbOpt.profile)"
        return $false
    }
    if (Test-Path -LiteralPath (Join-Path $Arm 'bin\arm-none-eabi-gcc.exe') -PathType Leaf) {
        $arguments.Add("-DARM_TOOLCHAIN_PATH=$(ConvertTo-SbCmakePath $Arm)")
    }
    if (Test-Path -LiteralPath (Join-Path $Ninja 'ninja.exe') -PathType Leaf) {
        $arguments.Add("-DNINJA=$(ConvertTo-SbCmakePath (Join-Path $Ninja 'ninja.exe'))")
    }
    if ($arguments.Count -lt 2) {
        $arguments.AddRange([string[]]@('-DCMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH=OFF',
                                        '-DCMAKE_FIND_USE_CMAKE_SYSTEM_PATH=OFF',
                                        '-DCMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH=OFF'))
    }
    if ($script:SbOpt.no_download -eq '1') {
        $arguments.Add('-DSB_NO_DOWNLOAD=ON')
    }
    Write-SbSay "(a) cmake $($arguments -join ' ') -P script/build-lpc.cmake"
    $arguments.AddRange([string[]]@('-P', 'script/build-lpc.cmake'))
    $code = Invoke-SbLogged $Cmake $arguments -Dir $Lib -Environment @{
        ARM_TOOLCHAIN_PATH = $null; SOURCE_DATE_EPOCH = $SbSourceDateEpoch
    }
    if ($code -ne 0) {
        Write-SbSay '(a) FAIL: build-lpc.cmake failed, see setup.log'
        return $false
    }
    Write-SbSay '(a) PASS'
    return $true
}

# PATH for the builds: Ninja, the folder of CMake, then PATH
function Get-SbBuildPath([string]$Cmake, [string]$Ninja) {
    $dirs = @($Ninja)
    if ([System.IO.Path]::IsPathFullyQualified($Cmake)) {
        $dirs += Split-Path -Parent $Cmake
    }
    return (($dirs + $env:PATH) -join ';')
}

# Step 7 (b): out8-bcu1 of the apps with the Arm GNU Toolchain and Ninja from tools\
function Test-SbOut8([string]$Cmake, [string]$Arm, [string]$Ninja) {
    $dir = Join-Path $SbAppsDir 'actuators\outputs\out8-bcu1'
    $build = Join-Path $dir 'cmake-build\arm'
    $failed = $false
    if (-not (Test-Path -LiteralPath (Join-Path $dir 'CMakePresets.json') -PathType Leaf)) {
        Write-SbSay "(b) FAIL: $dir\CMakePresets.json missing"
        return $false
    }
    if (-not (Test-Path -LiteralPath (Join-Path $Arm 'bin\arm-none-eabi-gcc.exe') -PathType Leaf) -or
        -not (Test-Path -LiteralPath (Join-Path $Ninja 'ninja.exe') -PathType Leaf)) {
        Write-SbSay '(b) FAIL: no Arm GNU Toolchain or Ninja in tools\ (from step 4)'
        return $false
    }
    Write-SbSay '(b) out8-bcu1: cmake --workflow --preset build-arm-all --fresh'
    $code = Invoke-SbLogged $Cmake @('--workflow', '--preset', 'build-arm-all', '--fresh') -Dir $dir -Environment @{
        ARM_TOOLCHAIN_PATH = (ConvertTo-SbCmakePath $Arm); PATH = (Get-SbBuildPath $Cmake $Ninja)
        SOURCE_DATE_EPOCH = $SbSourceDateEpoch
    }
    if ($code -ne 0) {
        Write-SbSay '(b) FAIL: out8-bcu1 build failed, see setup.log'
        return $false
    }
    # Each built configuration needs an image, also when the workflow ends with 0. Ninja Multi-Config creates the
    # folder of each configuration when it configures, the workflow builds only some of them: a configuration counts
    # as built when its folder has a link output (*.elf, *.axf) or an image (*.bin).
    $configs = 0
    $ninjaFiles = @(Get-ChildItem -LiteralPath $build -Filter 'build-*.ninja' -File -ErrorAction SilentlyContinue)
    foreach ($ninjaFile in $ninjaFiles) {
        $config = $ninjaFile.BaseName.Substring('build-'.Length)
        $configDir = Join-Path $build $config
        $outputs = @(Get-ChildItem -LiteralPath $configDir -File -ErrorAction SilentlyContinue |
                     Where-Object { $_.Extension -in @('.elf', '.axf', '.bin') })
        if ($outputs.Count -eq 0) {
            continue
        }
        $configs++
        $bins = @($outputs | Where-Object { $_.Extension -eq '.bin' })
        if ($bins.Count -eq 0) {
            Write-SbSay "(b) FAIL: no $config image in cmake-build/arm/$config, see setup.log"
            $failed = $true
        } else {
            Write-SbSay "(b) $($bins.Count) $config images"
        }
    }
    if ($configs -eq 0) {
        Write-SbSay '(b) FAIL: no configuration built in cmake-build/arm, see setup.log'
        $failed = $true
    }
    if ($failed) {
        return $false
    }
    Write-SbSay '(b) PASS'
    return $true
}

# Step 7 (c): host tests of the library as in the CI
function Test-SbHostTests([string]$Lib, [string]$Cmake, [string]$Ninja) {
    $dir = Join-Path $Lib 'test\lib-test-cases'
    $buildEnv = @{ PATH = (Get-SbBuildPath $Cmake $Ninja) }
    $ctest = 'ctest'
    if ([System.IO.Path]::IsPathFullyQualified($Cmake)) {
        $ctest = Join-Path (Split-Path -Parent $Cmake) 'ctest.exe'
    }
    Write-SbSay '(c) host tests in test/lib-test-cases (x64, debug-x64, test-debug-x64)'
    if ((Invoke-SbLogged $Cmake @('--preset', 'x64') -Dir $dir -Environment $buildEnv) -eq 0 -and
        (Invoke-SbLogged $Cmake @('--build', '--preset', 'debug-x64') -Dir $dir -Environment $buildEnv) -eq 0 -and
        (Invoke-SbLogged $ctest @('--preset', 'test-debug-x64', '--output-on-failure', '--no-tests=error') -Dir $dir `
             -Environment $buildEnv) -eq 0) {
        Write-SbSay '(c) PASS'
        return $true
    }
    Write-SbSay '(c) FAIL: host tests failed, see setup.log'
    return $false
}

# Environment of the RP2350 builds: the Pico SDK and picotool of step 4, paths with / as CMake takes them
function Get-SbRpEnvironment([string]$Cmake, [string]$Ninja) {
    return @{
        PICO_SDK_PATH = (ConvertTo-SbCmakePath (Get-SbStateValue 'tool.pico_sdk'))
        PICOTOOL_DIR = (ConvertTo-SbCmakePath (Get-SbStateValue 'tool.picotool_dir'))
        PATH = (Get-SbBuildPath $Cmake $Ninja)
    }
}

# Step 7 (d): RP2350 builds as in the CI and on Linux, two examples of the library and out8-bcu1 of the apps, with the
# Arm GNU Toolchain and Ninja of step 4. picotool comes from PICOTOOL_DIR, so the Pico SDK builds no host tool.
function Test-SbRpBuilds([string]$Lib, [string]$Cmake, [string]$Arm, [string]$Ninja) {
    $failed = $false
    if (-not (Test-Path -LiteralPath (Join-Path $Arm 'bin\arm-none-eabi-gcc.exe') -PathType Leaf) -or
        -not (Test-Path -LiteralPath (Join-Path $Ninja 'ninja.exe') -PathType Leaf)) {
        Write-SbSay '(d) FAIL: no Arm GNU Toolchain or Ninja in tools\ (from step 4)'
        return $false
    }
    $buildEnv = Get-SbRpEnvironment $Cmake $Ninja
    $buildEnv.ARM_TOOLCHAIN_PATH = ConvertTo-SbCmakePath $Arm
    $buildEnv.SOURCE_DATE_EPOCH = $SbSourceDateEpoch
    foreach ($dir in @((Join-Path $Lib 'examples\rp2350-smoke'), (Join-Path $Lib 'examples\rp2350-knx-bcu1'),
                       (Join-Path $SbAppsDir 'actuators\outputs\out8-bcu1'))) {
        if (-not (Test-Path -LiteralPath (Join-Path $dir 'CMakePresets.json') -PathType Leaf)) {
            Write-SbSay "(d) FAIL: $dir\CMakePresets.json missing"
            $failed = $true
            continue
        }
        Write-SbSay ("(d) $([System.IO.Path]::GetRelativePath($SbRoot, $dir)): cmake --workflow --preset " +
                     'build-rp2350-pico2-all --fresh')
        $code = Invoke-SbLogged $Cmake @('--workflow', '--preset', 'build-rp2350-pico2-all', '--fresh') -Dir $dir `
                                -Environment $buildEnv
        if ($code -ne 0) {
            Write-SbSay "(d) FAIL: RP2350 build in $dir failed, see setup.log"
            $failed = $true
        }
    }
    if ($failed) {
        return $false
    }
    Write-SbSay '(d) PASS'
    return $true
}

# Step 7 (e): host tests of the RP2350 port as in the CI
function Test-SbRpHostTests([string]$Lib, [string]$Cmake, [string]$Ninja) {
    Write-SbSay '(e) RP2350 host tests in test/rp2350-host (workflow host-test)'
    $code = Invoke-SbLogged $Cmake @('--workflow', '--preset', 'host-test', '--fresh') `
                            -Dir (Join-Path $Lib 'test\rp2350-host') -Environment (Get-SbRpEnvironment $Cmake $Ninja)
    if ($code -eq 0) {
        Write-SbSay '(e) PASS'
        return $true
    }
    Write-SbSay '(e) FAIL: RP2350 host tests failed, see setup.log'
    return $false
}

# Step 7 (f): openocd --version and the target configurations for the RP2350 and the LPC11xx
function Test-SbOpenOcd([string]$OpenOcd) {
    $exe = Join-Path $OpenOcd 'bin\openocd.exe'
    $failed = $false
    if ($OpenOcd -eq '' -or -not (Test-Path -LiteralPath $exe -PathType Leaf)) {
        Write-SbSay "(f) FAIL: no OpenOCD in $OpenOcd"
        return $false
    }
    $line = Get-SbFirstLine (Get-SbProgram $exe 'SB_SETUP_FAKE_OPENOCD_PROGRAM') @('--version') -WithErrors
    if ($script:SbFirstLineCode -ne 0 -or $line -eq '') {
        Write-SbSay "(f) FAIL: $exe --version failed: $line"
        return $false
    }
    $script:SbStateValues['openocd.version'] = $line
    Write-SbSay "(f) $line"
    foreach ($cfg in @('target\rp2350.cfg', 'target\lpc11xx.cfg')) {
        if (Test-Path -LiteralPath (Join-Path $OpenOcd "openocd\scripts\$cfg") -PathType Leaf) {
            Write-SbSay "(f) $($cfg.Replace('\', '/')) found"
        } else {
            Write-SbSay "(f) FAIL: $OpenOcd\openocd\scripts\$cfg missing"
            $failed = $true
        }
    }
    if ($failed) {
        return $false
    }
    Write-SbSay '(f) PASS'
    return $true
}

# Step 7 (h), only with --probe-check: OpenOCD with the configuration of <target> in openocd/ of the library
# (SbProbeCfg) connects to the probe and the target and only reads: init, targets, shutdown (no flash, no reset)
function Test-SbProbe([string]$OpenOcd, [string]$Lib, [string]$Target) {
    $cfg = "openocd/$($SbProbeCfg[$Target])"
    $exe = Join-Path $OpenOcd 'bin\openocd.exe'
    if ($OpenOcd -eq '' -or -not (Test-Path -LiteralPath $exe -PathType Leaf) -or
        -not (Test-Path -LiteralPath (Join-Path $Lib $cfg) -PathType Leaf)) {
        Write-SbSay "(h) FAIL ($Target): no OpenOCD in $OpenOcd or no $cfg in the library"
        return $false
    }
    Write-SbSay "(h) probe check of the ${Target}: openocd -f $cfg -c init -c targets -c shutdown"
    $code = Invoke-SbLogged (Get-SbProgram $exe 'SB_SETUP_FAKE_OPENOCD_PROGRAM') @(
        '-s', (Join-Path $OpenOcd 'openocd\scripts'), '-f', $cfg, '-c', 'init', '-c', 'targets', '-c', 'shutdown'
    ) -Dir $Lib
    if ($code -ne 0) {
        Write-SbSay "(h) FAIL ($Target): OpenOCD found no probe or no target, see setup.log"
        return $false
    }
    Write-SbSay "(h) PASS ($Target)"
    return $true
}

# Step 7 (i): the IDE without hardware and without a window. It starts with --version; VS Code has the pinned version,
# commit and extensions (code.cmd --list-extensions --show-versions), CLion the pinned version; the files in
# workspace\ are there, the JSON files are valid (ConvertFrom-Json) and the compile_commands.json that the code
# completion of VS Code takes are there. Debugging on the board stays manual.
function Test-SbIde([string]$Ide) {
    $ws = Join-Path $SbRoot 'workspace'
    $failed = $false
    $json = @()
    if ($Ide -eq 'vscode') {
        $dir = Get-SbStateValue 'tool.vscode'
        $code = Join-Path $dir 'bin\code.cmd'
        $files = @(Join-Path $ws 'code.cmd')
        $json = @((Join-Path $ws 'selfbus.code-workspace'), (Join-Path $ws '.vscode\tasks.json'),
                  (Join-Path $ws '.vscode\launch.json'))
        $out = @()
        if ($dir -ne '' -and (Test-Path -LiteralPath $code -PathType Leaf)) {
            $out = @(Get-SbLines $code @('--version'))
        }
        if ($out.Count -lt 2) {
            Write-SbSay "(i) FAIL: VS Code in $dir does not start with --version, see setup.log"
            Write-SbLog "code --version: exit code $script:SbFirstLineCode, $($out -join ' | ')"
            return $false
        }
        $script:SbStateValues['ide.version'] = "$($out[0]), commit $($out[1])"
        if ($out[0] -cne (Get-SbPinValue 'VSCODE_VERSION') -or $out[1] -cne (Get-SbPinValue 'VSCODE_COMMIT')) {
            Write-SbSay ("(i) FAIL: VS Code $($script:SbStateValues['ide.version']), pinned are " +
                         "$(Get-SbPinValue 'VSCODE_VERSION') and $(Get-SbPinValue 'VSCODE_COMMIT')")
            $failed = $true
        } else {
            Write-SbSay "(i) VS Code $($script:SbStateValues['ide.version'])"
        }
        $list = @(Get-SbLines $code @('--list-extensions', '--show-versions'))
        $found = @()
        foreach ($name in @((Get-SbPinValue 'VSCODE_EXTENSIONS') -split ' ' | Where-Object { $_ -ne '' })) {
            $id = "$(Get-SbPinValue "VSCODE_EXT_${name}_ID")@$(Get-SbPinValue "VSCODE_EXT_${name}_VERSION")"
            if ($list -contains $id) {
                $found += $id
            } else {
                Write-SbSay "(i) FAIL: extension $id is not installed"
                $failed = $true
            }
        }
        $script:SbStateValues['ide.extensions'] = $found -join ', '
        if ($found.Count -eq 0) {
            Write-SbSay '(i) extensions: none'
        } else {
            Write-SbSay "(i) extensions: $($found -join ', ')"
        }
    } elseif ($Ide -eq 'mcuxpresso') {
        # The IDE has no --version; it is not started, 7j builds with it headless. The version comes from its product
        # plugin, as in step 5.
        $dir = Get-SbStateValue 'tool.mcuxpresso'
        $files = @(Join-Path $ws 'mcuxpresso.cmd')
        if ($dir -eq '' -or -not (Test-Path -LiteralPath (Join-Path $dir 'ide\mcuxpressoidec.exe') -PathType Leaf)) {
            Write-SbSay "(i) FAIL: no MCUXpresso IDE in $dir\ide\mcuxpressoidec.exe"
            return $false
        }
        $found = Get-SbMcuxVersion $dir
        $script:SbStateValues['ide.version'] = "MCUXpresso IDE $found"
        if ($found -cne (Get-SbPinValue 'MCUXPRESSO_VERSION')) {
            Write-SbSay ("(i) FAIL: MCUXpresso IDE $found in $dir, pinned is " +
                         "$(Get-SbPinValue 'MCUXPRESSO_VERSION')")
            $failed = $true
        } else {
            Write-SbSay "(i) MCUXpresso IDE $found in $dir"
        }
    } else {
        # clion64.exe is a program without a console and prints nothing; clion.bat starts the same IDE with java.exe of
        # its runtime in the console, like clion.sh on Linux
        # The version line "CLion <version>" is looked for in all lines: the runtime may write warnings before it.
        # A time limit ends a CLion that does not return (a dialog, a lock of its folders).
        $dir = Get-SbStateValue 'tool.clion'
        $exe = Join-Path $dir 'bin\clion.bat'
        $files = @(Join-Path $ws 'clion.cmd')
        $seconds = $SbVersionTimeout
        if ($env:SB_SETUP_FAKE_CLION_TIMEOUT) {
            $seconds = [int]$env:SB_SETUP_FAKE_CLION_TIMEOUT
        }
        if ($dir -eq '' -or -not (Test-Path -LiteralPath $exe -PathType Leaf)) {
            Write-SbSay "(i) FAIL: CLion in $dir does not start with --version, $exe is missing"
            return $false
        }
        $code = Invoke-SbTimed (Get-SbProgram $exe 'SB_SETUP_FAKE_CLION_PROGRAM') @('--version') $seconds -Quiet
        $version = @($script:SbTimedLines | Where-Object { $_ -match '^\s*CLion\s+[0-9]' } | Select-Object -First 1)
        if ($code -eq 124) {
            Write-SbSay "(i) FAIL: CLion in $dir hit the time limit of $seconds s with --version, see setup.log"
            return $false
        }
        if ($code -ne 0 -or $version.Count -eq 0) {
            Write-SbSay ("(i) FAIL: CLion in $dir does not start with --version (exit code $code, " +
                         "$($script:SbTimedLines.Count) lines without a version line), see setup.log")
            return $false
        }
        $line = $version[0].Trim()
        $script:SbStateValues['ide.version'] = $line
        if (-not $line.Contains((Get-SbPinValue 'CLION_VERSION'))) {
            Write-SbSay "(i) FAIL: $line, pinned is CLion $(Get-SbPinValue 'CLION_VERSION')"
            $failed = $true
        } else {
            Write-SbSay "(i) $line"
        }
    }
    foreach ($file in $files + $json) {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
            Write-SbSay "(i) FAIL: $file missing"
            $failed = $true
        }
    }
    if ($json.Count -gt 0 -and -not $failed) {
        $bad = @()
        foreach ($file in $json) {
            try {
                $null = [System.IO.File]::ReadAllText($file) | ConvertFrom-Json -ErrorAction Stop
            } catch {
                $bad += "${file}: $($_.Exception.Message)"
            }
        }
        if ($bad.Count -gt 0) {
            Write-SbSay "(i) FAIL: not valid JSON: $($bad -join '; ')"
            $failed = $true
        } else {
            Write-SbSay '(i) workspace files are valid JSON'
        }
    }
    # The code completion of VS Code takes the compile_commands.json of the build check (C_Cpp.default.compileCommands)
    if ($Ide -eq 'vscode') {
        foreach ($project in Get-SbWorkspaceProjects) {
            $file = Get-SbCompileCommands $project
            if ((Test-Path -LiteralPath (Join-Path $project 'CMakePresets.json') -PathType Leaf) -and
                -not (Test-Path -LiteralPath $file -PathType Leaf)) {
                Write-SbSay "(i) FAIL: $file missing, the code completion of VS Code needs it"
                $failed = $true
            }
        }
    }
    if ($failed) {
        return $false
    }
    Write-SbSay '(i) PASS'
    return $true
}

# Step 7 (j): the MCUXpresso IDE builds headless in its workspace, each build of SbMcuxBuilds with -cleanBuild and a
# time limit; PASS needs the exit code 0, "0 errors" in each result line of the IDE and no "Build Failed" (CDT writes
# it when a build fails, also besides a count of errors). The .cproject files that the IDE rewrote are reset (only
# those without changes before); then git status of the library and of the apps must be empty, otherwise the changed
# files are listed; a .cproject that had changes of the developer before (SbMcuxOwn) is marked, it may hold the
# rewrite of the IDE as well. The size of the outputs is only shown.
function Test-SbMcuxBuild {
    $lib = Get-SbLibDir
    $dir = Get-SbStateValue 'tool.mcuxpresso'
    if ($dir -eq '' -or -not (Test-Path -LiteralPath (Join-Path $dir 'ide\mcuxpressoidec.exe') -PathType Leaf)) {
        Write-SbSay "(j) FAIL: no MCUXpresso IDE in $dir\ide\mcuxpressoidec.exe"
        return $false
    }
    $git = Get-SbGitForTools
    $failed = $false
    $seconds = Get-SbMcuxTimeout $SbMcuxBuildTimeout
    Save-SbMcuxClean
    foreach ($build in $SbMcuxBuilds) {
        $project = $build.Split('/')[0]
        $config = $build.Substring($project.Length + 1)
        Write-SbSay "(j) MCUXpresso headless -cleanBuild $build"
        $code = Invoke-SbMcuxHeadless $seconds @('-cleanBuild', $build)
        $results = @($script:SbTimedLines | ForEach-Object {
            [regex]::Matches($_, 'Build Finished\. [0-9]* errors|Build Failed') | ForEach-Object { $_.Value }
        })
        if ($code -ne 0 -or $results.Count -eq 0) {
            Write-SbSay ("(j) FAIL: $build $(Get-SbHeadlessEnd $code $seconds), $($results.Count) build results, see " +
                         'setup.log')
            $failed = $true
        }
        foreach ($result in $results) {
            if ($result -cne 'Build Finished. 0 errors') {
                Write-SbSay "(j) FAIL: ${build}: $($result -replace '^Build Finished\. ', ''), see setup.log"
                $failed = $true
            }
        }
        # Size only as information: the outputs in the folder of the configuration
        foreach ($folder in Get-SbMcuxProjects) {
            if ((Get-SbEclipseName $folder) -ne $project) {
                continue
            }
            $outputs = @(Get-ChildItem -LiteralPath (Join-Path $folder $config) -File -ErrorAction SilentlyContinue |
                         Where-Object { $_.Extension -in @('.axf', '.a', '.bin') } | Sort-Object Name)
            foreach ($file in $outputs) {
                Write-SbSay "(j) ${build}: $($file.Name) $($file.Length) bytes (information)"
            }
        }
    }
    Reset-SbMcuxRewrites 'build'
    $changes = @(Get-SbLines $git @('-C', $lib, 'status', '--porcelain') | ForEach-Object { "lib:  $_" }) + @(
        Get-SbLines $git @('-C', $SbAppsDir, 'status', '--porcelain') |
        ForEach-Object { "apps: $_" })
    if ($changes.Count -gt 0) {
        Write-SbSay '(j) FAIL: the repositories have changes after the build (git status --porcelain):'
        foreach ($line in $changes) {
            # "lib:  " or "apps: ", the status XY and a space, then the path (in quotes if it has a space)
            $path = $line.Substring(9).Trim('"')
            if ($script:SbMcuxOwn.Contains("$($line.Split(':')[0]):$path")) {
                Write-SbSay ("(j)   $line (changed before the build; the IDE may have rewritten it too, check before " +
                             'you commit)')
            } else {
                Write-SbSay "(j)   $line"
            }
        }
        $failed = $true
    } else {
        Write-SbSay '(j) git status of the library and the apps: no changes'
    }
    if ($failed) {
        return $false
    }
    Write-SbSay '(j) PASS'
    return $true
}

# The part "not in the folder" of setup-report.txt: what the installer of NXP put outside of the setup folder and how
# to remove it. The uninstaller is the one NXP's installer puts into the folder of the IDE; the other folders in
# C:\nxp and the folders the IDE writes to the user profile are looked for now. Nothing is removed.
function Get-SbReportNotInFolder {
    $dir = Get-SbStateValue 'tool.mcuxpresso'
    if ($script:SbOpt.ide -ne 'mcuxpresso' -or $dir -eq '') {
        return
    }
    ''
    'Not in the folder:'
    "  ${dir}: MCUXpresso IDE, installed $(Get-SbReportValue 'mcuxpresso.installed')"
    $uninstall = @(Get-ChildItem -LiteralPath $dir -Filter 'unins*.exe' -File -ErrorAction SilentlyContinue |
                   Sort-Object Name)
    if ($uninstall.Count -gt 0) {
        "    remove it in the Windows settings (Apps, `"MCUXpresso IDE`") or with $($uninstall[0].FullName)"
    } else {
        '    remove it in the Windows settings (Apps, "MCUXpresso IDE")'
    }
    $base = Split-Path -Parent $dir
    $others = @(Get-ChildItem -LiteralPath $base -Directory -ErrorAction SilentlyContinue |
                Where-Object { $_.FullName -ne $dir } | Sort-Object Name | ForEach-Object { $_.Name })
    if ($others.Count -gt 0) {
        "  Other folders in ${base}: $($others -join ', ')"
        ("    NXP's installer may have added them (LinkServer, MCU-Link, LPCScrypt); remove them in the Windows " +
         'settings (Apps) if nothing else needs them')
    }
    "  NXP's installer may also have installed USB drivers of the NXP and SEGGER debug probes (Windows settings, Apps)"
    $homes = @()
    foreach ($name in @('.eclipse', '.p2', '.nxp', 'mcuxpresso', 'MCUXpressoIDE',
                        "Documents\MCUXpressoIDE_$(Get-SbPinValue 'MCUXPRESSO_VERSION')")) {
        $path = Join-Path $env:USERPROFILE $name
        if (Test-Path -LiteralPath $path -PathType Container) {
            $homes += $path
        }
    }
    if ($homes.Count -gt 0) {
        "  Folders of the IDE in your user profile: $($homes -join ' ')"
        '    remove them by hand after removing the IDE, .eclipse and .p2 only if no other Eclipse uses them'
    }
}

# The part IDE of setup-report.txt
function Get-SbReportIde {
    $ws = Join-Path $SbRoot 'workspace'
    'IDE:'
    if ($script:SbOpt.ide -eq 'vscode') {
        $vscode = Get-SbReportValue 'tool.vscode'
        "  VS Code:    $(Get-SbReportValue 'ide.version'), portable mode, settings and extensions in data\ ($vscode)"
        "  Extensions: $(Get-SbReportValue 'ide.extensions')"
        '              no other extensions are needed; recommendations are off'
        $missing = Get-SbStateValue 'ide.settings_missing'
        if ($missing -ne '') {
            "  Settings:   $vscode\data\user-data\User\settings.json existed before the setup and lacks $missing;"
            '              delete it and run the setup again with --restart to get them'
        }
        "  Space:      $SbVscodeSpace in tools\ with the extensions"
        "  Start:      $ws\code.cmd (loads selfbus-env.cmd)"
        "  Workspace:  $ws\selfbus.code-workspace, tasks and launch configuration in $ws\.vscode"
        '  First start: confirm "Trust" for the folders of the workspace, the extensions start only then;'
        '              the code completion takes the compile_commands.json of the build check'
        '  Build:      "CMake: Select Configure Preset" once in each project, then "CMake: Build"'
        if ($script:SbOpt.no_rp -eq '1') {
            '  RP2350 flash and debug: not set up (--no-rp)'
        } else {
            $flash = '"RP2350: flash over USB (BOOTSEL, picotool load -x)"'
            if ($script:SbOpt.no_debug -ne '1') {
                $flash += ' and "RP2350: flash over the probe (OpenOCD program)"'
            }
            "  Flash:      tasks $flash, for the launch target of CMake Tools"
            if ($script:SbOpt.no_debug -eq '1') {
                '  Debug:      not set up (--no-debug)'
            } else {
                '  Debug:      "RP2350: debug over the probe (Cortex-Debug, OpenOCD)": manual, needs the board'
            }
        }
    } elseif ($script:SbOpt.ide -eq 'clion') {
        "  CLion:      $(Get-SbReportValue 'ide.version') ($(Get-SbReportValue 'tool.clion'))"
        '  License:    your own JetBrains license (or the trial), CLion asks at the first start'
        '  First start: confirm "Trust Project" when CLion opens a project'
        "  Space:      $SbClionSpace in tools\"
        "  Start:      $ws\clion.cmd (loads selfbus-env.cmd, so CLion finds CMake, Ninja and the toolchains)"
        ('  Projects:   open a folder with CMakePresets.json, e.g. ' +
         "$(Join-Path $SbAppsDir 'actuators\outputs\out8-bcu1'), and enable its presets")
        '              (Settings, Build, Execution, Deployment, CMake); nothing is written to .idea\'
        "  Profile:    $SbClionProfile"
        '  Flash, debug: picotool and OpenOCD from selfbus-env.cmd; debugging on the board: manual'
    } elseif ($script:SbOpt.ide -eq 'mcuxpresso') {
        ("  MCUXpresso: $(Get-SbReportValue 'ide.version') ($(Get-SbReportValue 'tool.mcuxpresso')), installed " +
         "$(Get-SbReportValue 'mcuxpresso.installed')")
        '  License:    accepted by you in the installer of NXP'
        "  Start:      $ws\mcuxpresso.cmd (loads selfbus-env.cmd)"
        "  Workspace:  $ws\mcuxpresso-ws: sblib, CMSIS_CORE_LPC11xx, logger and out8-bcu1 of the clones, not copied;"
        '              the IDE rewrites their .cproject files whenever it ends, also when you close its'
        "              window; do not commit that, reset it with git checkout -- '*.cproject' (if you"
        '              changed nothing else in them); the setup resets them after its own runs'
        "  Build:      7j builds $($SbMcuxBuilds -join ', ') headless"
        '  Debug:      not set up in the IDE (no LinkServer)'
    } else {
        '  none (--ide none)'
        return
    }
    '  LPC11xx debugging: not in the workspace yet; probe check with --probe-check --probe-target lpc1115'
}

# The first line of <exe> --version, or why there is none
function Get-SbToolVersion([string]$Exe) {
    if ($Exe -eq '' -or -not (Test-Path -LiteralPath $Exe -PathType Leaf)) {
        return 'not found'
    }
    $line = Get-SbFirstLine $Exe @('--version')
    if ($line -eq '') {
        return 'does not run'
    }
    return $line
}

# A string in single quotes for PowerShell
function ConvertTo-SbPsString([string]$Text) {
    return "'" + $Text.Replace("'", "''") + "'"
}

# The folders of the tools for PATH: Ninja, CMake (only from tools\, a CMake in PATH is there anyway), the Arm GNU
# Toolchain, picotool, OpenOCD and MinGit (only from tools\); relative to the setup folder
function Get-SbEnvDirs([string]$Cmake, [string]$Arm, [string]$Ninja) {
    $dirs = @($Ninja)
    if ($Cmake.StartsWith("$SbRoot\", [StringComparison]::OrdinalIgnoreCase)) {
        $dirs += Split-Path -Parent $Cmake
    }
    $dirs += Join-Path $Arm 'bin'
    $picotool = Get-SbStateValue 'tool.picotool_dir'
    if ($script:SbOpt.no_rp -ne '1' -and $picotool -ne '' -and
        (Test-Path -LiteralPath (Join-Path $picotool 'picotool.exe') -PathType Leaf)) {
        $dirs += $picotool
    }
    $openocd = Get-SbStateValue 'tool.openocd'
    if ($script:SbOpt.no_debug -ne '1' -and $openocd -ne '' -and
        (Test-Path -LiteralPath (Join-Path $openocd 'bin\openocd.exe') -PathType Leaf)) {
        $dirs += Join-Path $openocd 'bin'
    }
    $git = Get-SbStateValue 'tool.git'
    if ($git.StartsWith("$SbRoot\", [StringComparison]::OrdinalIgnoreCase)) {
        $dirs += Split-Path -Parent $git
    }
    return @($dirs | ForEach-Object { [System.IO.Path]::GetRelativePath($SbRoot, $_) })
}

# selfbus-env.ps1 (dot-source it) and selfbus-env.cmd (call it): ARM_TOOLCHAIN_PATH, SB_PATH_TO_SBLIB_REPO (the
# library for cmake/sblib_repo.cmake of the apps, without the warning of its fallback) and PATH. The paths are relative
# to the folder of the file, so they hold no other characters than the names of the tools.
function Write-SbEnv([string]$Cmake, [string]$Arm, [string]$Ninja) {
    $now = Get-Date -Format 'yyyy-MM-dd HH:mm:ss'
    $dirs = Get-SbEnvDirs $Cmake $Arm $Ninja
    $armRel = [System.IO.Path]::GetRelativePath($SbRoot, $Arm)
    $head = @(
        "Profile $($script:SbOpt.profile)"
        "lib  $($script:SbOpt.lib_url) $($script:SbOpt.lib_branch) $(Get-SbStateValue 'hash.lib')"
        "apps $($script:SbOpt.apps_url) $($script:SbOpt.apps_branch) $(Get-SbStateValue 'hash.apps')"
    )
    $ps = [System.Collections.Generic.List[string]]::new()
    $ps.Add("# Written by selfbus-setup.ps1 $now. Use: . selfbus-env.ps1 (with its path)")
    $ps.AddRange([string[]]@($head | ForEach-Object { "# $_" }))
    # Variables with a folder of the setup, as path relative to it; CMake takes them with / like ARM_TOOLCHAIN_PATH
    $vars = [ordered]@{
        ARM_TOOLCHAIN_PATH = $armRel
        SB_PATH_TO_SBLIB_REPO = [System.IO.Path]::GetRelativePath($SbRoot, (Get-SbLibDir))
    }
    foreach ($pair in @(@('PICO_SDK_PATH', 'tool.pico_sdk'), @('PICOTOOL_DIR', 'tool.picotool_dir'))) {
        $value = Get-SbStateValue $pair[1]
        if ($script:SbOpt.no_rp -ne '1' -and $value -ne '') {
            $vars[$pair[0]] = [System.IO.Path]::GetRelativePath($SbRoot, $value)
        }
    }
    foreach ($name in $vars.Keys) {
        $ps.Add("`$env:$name = (Join-Path `$PSScriptRoot $(ConvertTo-SbPsString $vars[$name])).Replace('\', '/')")
    }
    $ps.Add('$env:PATH = ((@(' +(($dirs | ForEach-Object { ConvertTo-SbPsString $_ }) -join ', ') +
            ") | ForEach-Object { Join-Path `$PSScriptRoot `$_ }) -join ';') + ';' + `$env:PATH")
    [System.IO.File]::WriteAllLines($SbEnvPs1, $ps, $SbUtf8)
    $cmd = [System.Collections.Generic.List[string]]::new()
    $cmd.Add('@echo off')
    $cmd.Add("rem Written by selfbus-setup.ps1 $now. Use: call selfbus-env.cmd (with its path)")
    # Only ASCII in this file: cmd.exe reads it in the code page of the console
    $cmd.AddRange([string[]]@($head | ForEach-Object { 'rem ' + ($_ -replace '[^\x20-\x7e]', '?') }))
    foreach ($name in $vars.Keys) {
        $cmd.Add("set `"$name=%~dp0$($vars[$name])`"")
        $cmd.Add("set `"$name=%${name}:\=/%`"")
    }
    $cmd.Add('set "PATH=' + (($dirs | ForEach-Object { "%~dp0$_" }) -join ';') + ';%PATH%"')
    [System.IO.File]::WriteAllLines($SbEnvCmd, $cmd, [System.Text.Encoding]::ASCII)
    Write-SbSay "wrote $SbEnvPs1 and $SbEnvCmd"
}

# SHA-256 lines of the out8-bcu1 images as sha256sum writes them, paths relative to cmake-build/arm
function Get-SbImageHashes {
    $build = Join-Path $SbAppsDir 'actuators\outputs\out8-bcu1\cmake-build\arm'
    $bins = @(Get-ChildItem -LiteralPath $build -Directory -ErrorAction SilentlyContinue |
              ForEach-Object { Get-ChildItem -LiteralPath $_.FullName -Filter '*.bin' -File } |
              Sort-Object FullName)
    if ($bins.Count -eq 0) {
        return @('  (none)')
    }
    return @($bins | ForEach-Object {
        '{0}  {1}' -f (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant(),
                      [System.IO.Path]::GetRelativePath($build, $_.FullName).Replace('\', '/')
    })
}

function Write-SbReport([string]$Cmake, [string]$Arm, [string]$Ninja, [string]$Lib) {
    $summary = Join-Path $Lib 'build-lpc\build-lpc-summary.txt'
    $r = [System.Collections.Generic.List[string]]::new()
    $r.Add("Selfbus setup report, $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')")
    $r.Add('')
    $r.Add("Folder:  $SbRoot")
    $r.Add("Profile: $($script:SbOpt.profile)")
    $r.Add("lib:     $($script:SbOpt.lib_url) $($script:SbOpt.lib_branch) $(Get-SbStateValue 'hash.lib')")
    $r.Add("apps:    $($script:SbOpt.apps_url) $($script:SbOpt.apps_branch) $(Get-SbStateValue 'hash.apps')")
    $r.Add("Layout:  library $Lib next to the apps $SbAppsDir")
    $r.Add("SOURCE_DATE_EPOCH: $SbSourceDateEpoch")
    $r.Add('')
    $r.Add('Steps:')
    foreach ($step in $SbSteps + @('7a', '7b', '7c', '7d', '7e', '7f', '7g', '7h', '7i', '7j')) {
        $result = 'PASS (earlier run)'
        if ($script:SbResult.ContainsKey($step)) {
            $result = $script:SbResult[$step]
        }
        $r.Add(('  {0,-3} {1}' -f $step, $result))
    }
    $r.Add('')
    $r.Add('Tools:')
    $r.Add("  CMake:    $(Get-SbToolVersion (Get-SbExe $Cmake)) ($Cmake)")
    $r.Add("  Arm GNU:  $(Get-SbToolVersion (Join-Path $Arm 'bin\arm-none-eabi-gcc.exe')) ($Arm)")
    $r.Add("  Ninja:    $(Get-SbToolVersion (Join-Path $Ninja 'ninja.exe')) ($Ninja)")
    $r.Add("  Git:      $(Get-SbToolVersion (Get-SbStateValue 'tool.git')) ($(Get-SbStateValue 'tool.git'))")
    if ($script:SbOpt.no_rp -eq '1') {
        $r.Add('  Pico SDK, picotool: not set up (--no-rp)')
    } else {
        $r.Add(("  Pico SDK: $(Get-SbPinValue 'PICO_SDK_VERSION'), commit $(Get-SbStateValue 'hash.pico_sdk') " +
                "($(Get-SbStateValue 'tool.pico_sdk'))"))
        $r.Add(("  picotool: $(Get-SbPinValue 'PICOTOOL_VERSION') (release of pico-sdk-tools), SHA-256 " +
                "$(Get-SbStateValue 'hash.picotool') (PICOTOOL_DIR $(Get-SbStateValue 'tool.picotool_dir'))"))
    }
    if ($script:SbOpt.no_debug -eq '1') {
        $r.Add('  OpenOCD, USB, GDB: not set up (--no-debug)')
    } else {
        $r.Add(("  OpenOCD:  $(Get-SbReportValue 'openocd.version'), SHA-256 $(Get-SbReportValue 'hash.openocd') " +
                "($(Get-SbReportValue 'tool.openocd'))"))
        $r.Add("  GDB:      $(Get-SbReportValue 'gdb')")
        $r.Add("  USB:      $(Get-SbReportValue 'usb')")
    }
    $r.Add('')
    $r.AddRange([string[]]@(Get-SbReportIde))
    $r.AddRange([string[]]@(Get-SbReportNotInFolder))
    $r.Add('')
    $r.Add('build-lpc-summary.txt:')
    if (Test-Path -LiteralPath $summary -PathType Leaf) {
        $r.AddRange([string[]][System.IO.File]::ReadAllLines($summary))
    } else {
        $r.Add('  (missing)')
    }
    $r.Add('')
    $r.Add('out8-bcu1 images (SHA-256):')
    $r.AddRange([string[]](Get-SbImageHashes))
    $r.Add('')
    if ($script:SbResult.ContainsKey('7') -and $script:SbResult['7'] -eq 'FAIL') {
        $r.Add('The build check failed: fix the FAIL items first')
    }
    $r.Add('Next:')
    $r.AddRange([string[]]@(Get-SbFinalHints | ForEach-Object { "  $_" }))
    [System.IO.File]::WriteAllLines($SbReport, $r, $SbUtf8)
    Write-SbSay "wrote $SbReport"
}

# Full path of a program given as path or name in PATH, empty if there is none
function Get-SbExe([string]$Program) {
    if ([System.IO.Path]::IsPathFullyQualified($Program)) {
        return $Program
    }
    return (Get-SbPathCommand $Program)
}

# The last lines of a run, in setup-report.txt and on the console. The script changes no profile and no user
# environment variable.
function Get-SbFinalHints {
    if ($script:SbOpt.ide -eq 'vscode') {
        "Start VS Code: `"$(Join-Path $SbRoot 'workspace\code.cmd')`""
    } elseif ($script:SbOpt.ide -eq 'clion') {
        "Start CLion: `"$(Join-Path $SbRoot 'workspace\clion.cmd')`""
    } elseif ($script:SbOpt.ide -eq 'mcuxpresso') {
        "Start MCUXpresso: `"$(Join-Path $SbRoot 'workspace\mcuxpresso.cmd')`""
    }
    "Use in PowerShell: . `"$SbEnvPs1`""
    "Use in cmd.exe: call `"$SbEnvCmd`""
    'For every new PowerShell add the first line to your $PROFILE; the setup does not change it'
}

# Step 7: build check, selfbus-env.ps1, selfbus-env.cmd and report
function Invoke-SbStep7 {
    $lib = Get-SbLibDir
    $ok = $true
    if ($script:SbDryRun) {
        Write-SbSay "plan: (a) cmake [-D...] -P script/build-lpc.cmake in $lib (SOURCE_DATE_EPOCH=$SbSourceDateEpoch)"
        Write-SbSay 'plan: (b) cmake --workflow --preset build-arm-all in actuators/outputs/out8-bcu1'
        if ($script:SbOpt.with_host_tests -eq '1') {
            Write-SbSay 'plan: (c) host tests in test/lib-test-cases, if there is a host compiler in PATH'
        }
        if ($script:SbOpt.no_rp -eq '0') {
            Write-SbSay ('plan: (d) cmake --workflow --preset build-rp2350-pico2-all in examples/rp2350-smoke, ' +
                         'examples/rp2350-knx-bcu1 and out8-bcu1')
            if ($script:SbOpt.with_host_tests -eq '1') {
                Write-SbSay 'plan: (e) RP2350 host tests in test/rp2350-host, if there is a host compiler in PATH'
            }
        }
        if ($script:SbOpt.no_debug -eq '0') {
            Write-SbSay ('plan: (f) openocd --version, target/rp2350.cfg and target/lpc11xx.cfg; (g) ' +
                         'arm-none-eabi-gdb --version')
            if ($script:SbProbeCheck) {
                Write-SbSay ("plan: (h) probe check of the $($script:SbProbeTarget), openocd -f " +
                             "openocd/$($SbProbeCfg[$script:SbProbeTarget]) -c init -c targets -c shutdown")
            }
        }
        if ($script:SbOpt.ide -eq 'vscode') {
            Write-SbSay 'plan: (i) code --version, the pinned extensions of VS Code and the files in workspace\'
        } elseif ($script:SbOpt.ide -eq 'clion') {
            Write-SbSay 'plan: (i) clion.bat --version and the files in workspace\'
        } elseif ($script:SbOpt.ide -eq 'mcuxpresso') {
            Write-SbSay "plan: (i) the MCUXpresso IDE in $(Get-SbMcuxBase) and the files in workspace\"
            Write-SbSay ("plan: (j) mcuxpressoidec.exe -cleanBuild $($SbMcuxBuilds -join ', ') headless in " +
                         'workspace\mcuxpresso-ws, then git status of the library and the apps')
        }
        Write-SbSay "plan: write $SbEnvPs1, $SbEnvCmd and $SbReport"
        return
    }
    $cmake = Get-SbStateValue 'tool.cmake'
    if ($cmake -eq '') {
        $cmake = 'cmake'
    }
    $arm = Get-SbStateValue 'tool.arm'
    $ninja = Get-SbStateValue 'tool.ninja'
    if (Test-Path -LiteralPath (Join-Path $lib 'script\tool-pins.txt') -PathType Leaf) {
        Read-SbPins (Join-Path $lib 'script\tool-pins.txt')
    }
    if ($arm -eq '') {
        $arm = Join-Path $SbToolsDir "arm-gnu-toolchain-$(Get-SbPinValue 'ARM_GNU_VERSION')"
    }
    if ($ninja -eq '') {
        $ninja = Join-Path $SbToolsDir "ninja-$(Get-SbPinValue 'NINJA_VERSION')"
    }
    $script:SbResult['7a'] = 'PASS'
    if (-not (Test-SbBuildLpc $lib $cmake $arm $ninja)) {
        $script:SbResult['7a'] = 'FAIL'
        $ok = $false
    }
    $script:SbResult['7b'] = 'PASS'
    if (-not (Test-SbOut8 $cmake $arm $ninja)) {
        $script:SbResult['7b'] = 'FAIL'
        $ok = $false
    }
    $compiler = Get-SbHostCompiler
    if ($script:SbOpt.with_host_tests -eq '0') {
        $script:SbResult['7c'] = 'SKIP (no --with-host-tests)'
    } elseif ($compiler -eq '') {
        $script:SbResult['7c'] = 'SKIP (no host compiler g++, clang++ or cl in PATH)'
        Write-SbSay "(c) $($script:SbResult['7c'])"
    } elseif (Test-SbHostTests $lib $cmake $ninja) {
        $script:SbResult['7c'] = 'PASS'
    } else {
        $script:SbResult['7c'] = 'FAIL'
        $ok = $false
    }
    if ($script:SbOpt.no_rp -eq '1') {
        $script:SbResult['7d'] = 'SKIP (--no-rp)'
        $script:SbResult['7e'] = 'SKIP (--no-rp)'
    } else {
        $script:SbResult['7d'] = 'PASS'
        if (-not (Test-SbRpBuilds $lib $cmake $arm $ninja)) {
            $script:SbResult['7d'] = 'FAIL'
            $ok = $false
        }
        if ($script:SbOpt.with_host_tests -eq '0') {
            $script:SbResult['7e'] = 'SKIP (no --with-host-tests)'
        } elseif ($compiler -eq '') {
            $script:SbResult['7e'] = 'SKIP (no host compiler g++, clang++ or cl in PATH)'
            Write-SbSay "(e) $($script:SbResult['7e'])"
        } elseif (Test-SbRpHostTests $lib $cmake $ninja) {
            $script:SbResult['7e'] = 'PASS'
        } else {
            $script:SbResult['7e'] = 'FAIL'
            $ok = $false
        }
    }
    if ($script:SbOpt.no_debug -eq '1') {
        foreach ($step in @('7f', '7g', '7h')) {
            $script:SbResult[$step] = 'SKIP (--no-debug)'
        }
    } else {
        $script:SbResult['7f'] = 'PASS'
        if (-not (Test-SbOpenOcd (Get-SbStateValue 'tool.openocd'))) {
            $script:SbResult['7f'] = 'FAIL'
            $ok = $false
        }
        # GDB only warns: the build does not need it
        $script:SbResult['7g'] = 'PASS'
        if (-not (Test-SbGdb (Join-Path $arm 'bin\arm-none-eabi-gdb.exe'))) {
            $script:SbResult['7g'] = "WARN ($(Get-SbStateValue 'gdb'))"
        }
        if (-not $script:SbProbeCheck) {
            $script:SbResult['7h'] = 'SKIP (no --probe-check)'
        } elseif (Test-SbProbe (Get-SbStateValue 'tool.openocd') $lib $script:SbProbeTarget) {
            $script:SbResult['7h'] = "PASS ($($script:SbProbeTarget))"
        } else {
            $script:SbResult['7h'] = "FAIL ($($script:SbProbeTarget))"
            $ok = $false
        }
    }
    if ($script:SbOpt.ide -eq '' -or $script:SbOpt.ide -eq 'none') {
        $script:SbResult['7i'] = 'SKIP (--ide none)'
    } elseif (Test-SbIde $script:SbOpt.ide) {
        $script:SbResult['7i'] = 'PASS'
    } else {
        $script:SbResult['7i'] = 'FAIL'
        $ok = $false
    }
    if ($script:SbOpt.ide -ne 'mcuxpresso') {
        $script:SbResult['7j'] = 'SKIP (no --ide mcuxpresso)'
    } elseif (Test-SbMcuxBuild) {
        $script:SbResult['7j'] = 'PASS'
    } else {
        $script:SbResult['7j'] = 'FAIL'
        $ok = $false
    }
    Write-SbEnv $cmake $arm $ninja
    $script:SbResult['7'] = 'PASS'
    if (-not $ok) {
        $script:SbResult['7'] = 'FAIL'
    }
    Write-SbReport $cmake $arm $ninja $lib
    if (-not $ok) {
        Stop-SbSetup 5 "build check failed, see $SbReport and $SbLog"
    }
}

# The numbers of steps as ranges, e.g. 0 1 2 5 -> 0-2, 5
function Get-SbStepRanges([string[]]$Steps) {
    $out = [System.Collections.Generic.List[string]]::new()
    $first = -1
    $last = -1
    foreach ($step in @($Steps | ForEach-Object { [int]$_ }) + @(-2)) {
        if ($last -ge 0 -and $step -eq $last + 1) {
            $last = $step
            continue
        }
        if ($first -ge 0) {
            if ($last -ne $first) {
                $out.Add("$first-$last")
            } else {
                $out.Add("$first")
            }
        }
        $first = $step
        $last = $step
    }
    return ($out -join ', ')
}

# The last line of a run that passed; it names the steps of SbSkipped, which an earlier run had done and this run
# did not check again
function Get-SbFinishLine {
    $count = $script:SbSkipped.Count
    if ($count -eq 0) {
        return 'setup finished: all checks PASS'
    }
    if ($count -eq 1) {
        return ("setup finished: all checks PASS (step $($script:SbSkipped[0]) from an earlier run, not checked " +
                'again; run with --restart to check it again)')
    }
    return ("setup finished: all checks PASS (steps $(Get-SbStepRanges $script:SbSkipped) from an earlier run, not " +
            'checked again; run with --restart to check them again)')
}

# Step 5 done in an earlier run: names the MCUXpresso IDE that run set up (folder, version), or that it is gone
function Write-SbIdeOfEarlierRun {
    $dir = Get-SbStateValue 'tool.mcuxpresso'
    if ($script:SbOpt.ide -ne 'mcuxpresso' -or $dir -eq '') {
        return
    }
    if (Test-Path -LiteralPath (Join-Path $dir 'ide\mcuxpressoidec.exe') -PathType Leaf) {
        Write-SbSay ("$(Get-SbReportValue 'ide.version') in $dir (installed " +
                     "$(Get-SbReportValue 'mcuxpresso.installed')), workspace $SbRoot\workspace\mcuxpresso-ws")
    } else {
        Write-SbWarn ("the MCUXpresso IDE of the earlier run is gone ($dir\ide\mcuxpressoidec.exe); --restart sets " +
                      'it up again')
    }
}

# True if the console of this script was opened for it and closes when it ends: a double click on selfbus-setup.cmd
# (Explorer runs cmd.exe /c "<file>" in a new console) or cmd /c from the Run dialog. Then the processes of the console
# are only this script and its parent cmd.exe, which runs with /c. In a console that was open before (cmd.exe,
# PowerShell, Windows Terminal) the shell is in it as well, and an interactive cmd.exe runs without /c. Nobody can
# press a key without an interactive session, with redirected input or output, or in a hidden or missing console
# window (a scheduled task, Start-Process -WindowStyle Hidden): false then. Only read: the process list of the console
# (GetConsoleProcessList), its window (GetConsoleWindow, IsWindowVisible) and the command line of the parent.
function Test-SbOwnConsole {
    if (-not [Environment]::UserInteractive -or [Console]::IsInputRedirected -or [Console]::IsOutputRedirected) {
        return $false
    }
    try {
        $parent = (Get-Process -Id $PID).Parent
        if ($null -eq $parent -or $parent.ProcessName -ne 'cmd') {
            return $false
        }
        Add-Type -Namespace SbSetup -Name ConsoleInfo -MemberDefinition (
            '[DllImport("kernel32.dll")] public static extern uint GetConsoleProcessList(uint[] list, uint count);' +
            '[DllImport("kernel32.dll")] public static extern System.IntPtr GetConsoleWindow();' +
            '[DllImport("user32.dll")] public static extern bool IsWindowVisible(System.IntPtr window);')
        $window = [SbSetup.ConsoleInfo]::GetConsoleWindow()
        if ($window -eq [System.IntPtr]::Zero -or -not [SbSetup.ConsoleInfo]::IsWindowVisible($window)) {
            return $false
        }
        $list = [uint32[]]::new(8)
        $count = [SbSetup.ConsoleInfo]::GetConsoleProcessList($list, 8)
        if ($count -ne 2 -or @($list[0..1] | Where-Object { $_ -eq $PID -or $_ -eq $parent.Id }).Count -ne 2) {
            return $false
        }
        $line = (Get-CimInstance -ClassName Win32_Process -Filter "ProcessId = $($parent.Id)").CommandLine
        return ("$line" -match '(?i)(^|\s)/c(\s|"|$)')
    } catch {
        Write-SbLog "console check: $_"
        return $false
    }
}

# At the end of a run in a console of its own (Test-SbOwnConsole), the window stays open until a key is pressed, so
# that the result can be read; in any other console the script ends at once. With --yes it never waits, also when it
# stopped before the options were read (then the raw arguments count).
function Wait-SbWindow {
    if ($script:SbYes -or $script:SbArgs -contains '--yes' -or -not (Test-SbOwnConsole)) {
        return
    }
    $script:SbStep = '-'
    Write-SbSay 'Press any key to close this window'
    if ($env:SB_SETUP_FAKE_KEY) {
        Write-SbLog 'no key read (test hook)'
        return
    }
    try {
        $null = [Console]::ReadKey($true)
    } catch {
        Write-SbLog "$_"
    }
}

function Invoke-SbMain([string[]]$Arguments) {
    if ($null -eq $Arguments) {
        $Arguments = @()
    }
    Read-SbArguments $Arguments
    Set-Location -LiteralPath $SbRoot
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    Write-SbLog "=== selfbus-setup.ps1 $($Arguments -join ' ') (folder $SbRoot)"
    Start-SbChildren
    if ($script:SbDryRun) {
        Write-SbSay 'dry run: only the plan, nothing is downloaded or written except setup.log'
    }
    if ($script:SbResume -and $script:SbRestart) {
        Stop-SbSetup 2 '--resume continues the earlier run, --restart starts again: choose one'
    }
    if ($script:SbResume -and -not (Test-Path -LiteralPath $SbState -PathType Leaf)) {
        Stop-SbSetup 2 "--resume: there is no earlier run in $SbRoot ($SbState is missing); start without --resume"
    }
    # Before --restart moves the state: a stop for the earlier layout changes nothing
    Test-SbOldLayout
    if ((Test-Path -LiteralPath $SbState -PathType Leaf) -and $script:SbRestart) {
        if (-not $script:SbDryRun) {
            Move-Item -LiteralPath $SbState -Destination "$SbState.old" -Force
        }
        Write-SbSay 'restart: the earlier state is not used (repositories and tools stay)'
    } else {
        Read-SbState
        Merge-SbStateOptions
        if ($script:SbDone.Count -gt 0) {
            Write-SbSay "continuing an earlier run, done steps: $($script:SbDone -join ' ')"
        }
    }
    Test-SbMcuxNotYes
    if ($script:SbProbeCheck -and $script:SbOpt.no_debug -eq '1') {
        Stop-SbSetup 2 '--probe-check needs the debug tools, it does not work with --no-debug'
    }
    Select-SbProbeTarget
    foreach ($step in $SbSteps) {
        $script:SbStep = $step
        if (Test-SbStepDone $step) {
            Write-SbSay 'done in an earlier run'
            $script:SbSkipped.Add($step)
            if ($step -eq '5') {
                Write-SbIdeOfEarlierRun
            }
            # The probe check after a finished setup: only (h)
            if ($step -eq '7' -and $script:SbProbeCheck -and -not $script:SbDryRun) {
                Save-SbState
                if (-not (Test-SbProbe (Get-SbStateValue 'tool.openocd') (Get-SbLibDir) $script:SbProbeTarget)) {
                    Stop-SbSetup 5 "probe check failed, see $SbLog"
                }
            }
        } else {
            & "Invoke-SbStep$step"
            $script:SbResult[$step] = 'PASS'
            Set-SbStepDone $step
        }
        if ($script:SbStopAfter -eq $step) {
            Write-SbSay "stopped after step $step (--stop-after $step)"
            $script:SbEnded = $true
            exit 0
        }
    }
    $script:SbStep = '-'
    if ($script:SbDryRun) {
        Write-SbSay 'dry run finished'
    } else {
        Write-SbSay (Get-SbFinishLine)
        foreach ($line in Get-SbFinalHints) {
            Write-SbSay $line
        }
    }
    $script:SbEnded = $true
}

# Ctrl+C stops PowerShell between two commands and runs finally: an error is caught before, and every planned end
# sets SbEnded, so a run that is not ended there was interrupted. Windows sends Ctrl+C to every process of the
# console, the child processes end as well (those left are ended); the script ends with 130 as on Linux. The next
# start continues at the first open step as after any other stop.
$SbArgs = [string[]]$args
try {
    Invoke-SbMain $SbArgs
} catch {
    Write-SbLog "$($_.ScriptStackTrace)"
    Write-SbSay "ERROR: $_"
    $SbEnded = $true
    exit 1
} finally {
    if (-not $SbEnded) {
        Write-SbInterrupted
        Wait-SbWindow
        [Environment]::Exit(130)
    }
    Wait-SbWindow
}
