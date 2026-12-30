#Requires -Version 7.4
# Offline tests of script/setup/selfbus-setup.ps1 and its starter selfbus-setup.cmd: no network, no build. The
# environment of the script is set with its test hooks (SB_SETUP_*), the repositories are local fixtures.
#
# Usage: pwsh -NoProfile -File script/setup/test/test-setup.ps1 [work folder] [name pattern] [-Keep]
# The work folder (default: a new folder in TEMP) gets one subfolder per test, its name contains a space and an
# umlaut. It must be new or empty. With a name pattern (wildcards as in -like) only the matching tests run.
# After a run without a failed test the tests remove what they created in the work folder, and the work folder itself
# if they created it and it is empty then (otherwise a line says that it stays). After a failed test, or with -Keep,
# everything stays; after an abort too. The symbolic link of a test is always removed after the test (never its
# target); if that fails, a warning says so.

param([string]$Work = '', [string]$Pattern = '*', [switch]$Keep)

Set-StrictMode -Version 3.0
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

$SetupDir = Split-Path -Parent $PSScriptRoot
$Setup = Join-Path $SetupDir 'selfbus-setup.ps1'
$Starter = Join-Path $SetupDir 'selfbus-setup.cmd'
$PinsFile = Join-Path (Split-Path -Parent $SetupDir) 'tool-pins.txt'
$Pwsh = (Get-Process -Id $PID).Path
if ($Work -eq '') {
    $Work = Join-Path ([System.IO.Path]::GetTempPath()) ('sb-setup-test-' + [System.IO.Path]::GetRandomFileName())
}
if ((Test-Path -LiteralPath $Work) -and @(Get-ChildItem -LiteralPath $Work -Force).Count -gt 0) {
    throw "the work folder $Work is not empty; give a new or empty one"
}
$WorkCreated = -not (Test-Path -LiteralPath $Work)
$null = New-Item -ItemType Directory -Force -Path $Work
$Work = (Resolve-Path -LiteralPath $Work).ProviderPath
$Passed = 0
$Failed = 0
$Skipped = 0
$Number = 0
$Case = ''
$Dir = ''
$Out = ''
$Output = ''
$Rc = 0
# Paths in Work that the run created, removed after a run without a failed test; the folders of failed tests
$Created = [System.Collections.Generic.List[string]]::new()
$FailedDirs = [System.Collections.Generic.List[string]]::new()
$RemoveAttempts = 10
$Git = @('-c', 'user.name=test', '-c', 'user.email=test@example.invalid', '-c', 'init.defaultBranch=main', '-c',
         'core.autocrlf=false')
$Zeros = '0' * 64

# No test may reach the network: a download goes to a file:// address that does not exist unless a test sets it
$Nowhere = 'file:///nonexistent-sb-setup-test'
$BaseEnv = @{
    SB_SETUP_ARCH = 'X64'
    SB_SETUP_FAKE_WINDOWS_BUILD = '26100'
    SB_SETUP_FAKE_NET = 'ok'
    SB_SETUP_FAKE_FREE_KB = [string](50 * 1024 * 1024)
    SB_SETUP_FAKE_LONG_PATHS = '1'
    SB_SETUP_FAKE_CMAKE_VERSION = '3.28.3'
    SB_SETUP_FAKE_HOST_COMPILER = 'none'
    SB_SETUP_FAKE_GIT_IN_PATH = $null
    SB_SETUP_FAKE_GIT_BASE_URL = $Nowhere
    SB_SETUP_FAKE_CMAKE_BASE_URL = $Nowhere
    SB_SETUP_FAKE_ARM_GNU_BASE_URL = $Nowhere
    SB_SETUP_FAKE_NINJA_BASE_URL = $Nowhere
    SB_SETUP_FAKE_PWSH_BASE_URL = $Nowhere
    SB_SETUP_FAKE_PICOTOOL_BASE_URL = $Nowhere
    SB_SETUP_FAKE_PICO_SDK_GIT_URL = 'C:\nonexistent-sb-setup-test\pico-sdk'
    SB_SETUP_FAKE_PWSH_IN_PATH = $null
    ARM_TOOLCHAIN_PATH = $null
    SB_TEST_CMAKE_RC = $null
    SB_TEST_RP_RC = $null
}

# Stub cmake.cmd in PATH: --version, otherwise it writes its arguments and the environment of the build to
# SB_TEST_LOG; --workflow creates the build files of one Release image in the working folder and the
# compile_commands.json of the preset (not with SB_TEST_NO_COMPILE_COMMANDS). SB_TEST_CMAKE_RC is the exit code of
# every call, SB_TEST_RP_RC the one of the RP2350 workflow. SB_TEST_CMAKE_SLEEP waits that many seconds with ping.exe
# first and then writes "slept". SB_TEST_CMAKE_NOCTRL waits that many seconds in SB_TEST_PWSH, which ignores
# Ctrl+C, and then writes "ignored"; SB_TEST_CMAKE_ORPHAN starts it in the background and ends 2 s later.
$Stubs = Join-Path $Work 'stub tools'
$Created.Add($Stubs)
$null = New-Item -ItemType Directory -Force -Path $Stubs
[System.IO.File]::WriteAllLines((Join-Path $Stubs 'cmake.cmd'), [string[]]@(
    '@echo off'
    'if "%~1"=="--version" (echo cmake version 3.28.3& exit /b 0)'
    '>>"%SB_TEST_LOG%" echo %*'
    '>>"%SB_TEST_LOG%" echo env SOURCE_DATE_EPOCH=%SOURCE_DATE_EPOCH% ARM_TOOLCHAIN_PATH=%ARM_TOOLCHAIN_PATH%'
    '>>"%SB_TEST_LOG%" echo rpenv PICO_SDK_PATH=%PICO_SDK_PATH% PICOTOOL_DIR=%PICOTOOL_DIR% in %CD%'
    'if defined SB_TEST_CMAKE_SLEEP "%SystemRoot%\System32\ping.exe" -n %SB_TEST_CMAKE_SLEEP% 127.0.0.1 >nul'
    'if defined SB_TEST_CMAKE_SLEEP >>"%SB_TEST_LOG%" echo slept'
    'if defined SB_TEST_CMAKE_NOCTRL "%SB_TEST_PWSH%" -NoProfile -File "%~dp0noctrl.ps1" %SB_TEST_CMAKE_NOCTRL%'
    'if defined SB_TEST_CMAKE_NOCTRL >>"%SB_TEST_LOG%" echo ignored'
    'if defined SB_TEST_CMAKE_ORPHAN start "" /b "%SB_TEST_PWSH%" -nop -f "%~dp0noctrl.ps1" %SB_TEST_CMAKE_ORPHAN%'
    'if defined SB_TEST_CMAKE_ORPHAN "%SystemRoot%\System32\ping.exe" -n 3 127.0.0.1 >nul'
    'if defined SB_TEST_CMAKE_RC exit /b %SB_TEST_CMAKE_RC%'
    'if "%~3"=="build-rp2350-pico2-all" if defined SB_TEST_RP_RC exit /b %SB_TEST_RP_RC%'
    'if not "%~1"=="--workflow" exit /b 0'
    'if defined SB_TEST_NO_COMPILE_COMMANDS goto built'
    'set "SB_PRESET=arm"'
    'if "%~3"=="build-rp2350-pico2-all" set "SB_PRESET=rp2350-pico2"'
    'mkdir "cmake-build\%SB_PRESET%" 2>nul'
    'echo [] > "cmake-build\%SB_PRESET%\compile_commands.json"'
    ':built'
    'mkdir "cmake-build\arm\Release" 2>nul'
    'echo.>"cmake-build\arm\build-Release.ninja"'
    'echo image>"cmake-build\arm\Release\out8-bcu1.bin"'
    'exit /b 0'
), [System.Text.Encoding]::ASCII)
$BaseEnv.PATH = "$Stubs;$env:PATH"
# Stubs for the programs of the debug tools (the ZIPs of the fixtures hold text files as openocd.exe and
# arm-none-eabi-gdb.exe): openocd.cmd writes its arguments to SB_TEST_LOG and its version to the error output as
# OpenOCD does, SB_TEST_OPENOCD_RC is its exit code, SB_TEST_PROBE_RC the one of a probe check (no probe found);
# gdb.cmd fails with SB_TEST_GDB_RC
[System.IO.File]::WriteAllLines((Join-Path $Stubs 'openocd.cmd'), [string[]]@(
    '@echo off'
    '>>"%SB_TEST_LOG%" echo openocd %*'
    'if defined SB_TEST_OPENOCD_RC (echo Error: no device found 1>&2& exit /b %SB_TEST_OPENOCD_RC%)'
    'if "%~1"=="--version" (echo xPack Open On-Chip Debugger 0.12.0+dev-test 1>&2& exit /b 0)'
    'if not defined SB_TEST_PROBE_RC exit /b 0'
    'echo Error: unable to find a matching CMSIS-DAP device 1>&2'
    'exit /b %SB_TEST_PROBE_RC%'
), [System.Text.Encoding]::ASCII)
[System.IO.File]::WriteAllLines((Join-Path $Stubs 'gdb.cmd'), [string[]]@(
    '@echo off'
    'if defined SB_TEST_GDB_RC (echo gdb: missing python313.dll 1>&2& exit /b %SB_TEST_GDB_RC%)'
    'echo GNU gdb test 15.2'
    'exit /b 0'
), [System.Text.Encoding]::ASCII)
$BaseEnv.SB_SETUP_FAKE_OPENOCD_PROGRAM = Join-Path $Stubs 'openocd.cmd'
$BaseEnv.SB_SETUP_FAKE_GDB_PROGRAM = Join-Path $Stubs 'gdb.cmd'
# clion.cmd answers --version as CLion does (SB_TEST_CLION_VERSION instead of 9.9.9), SB_TEST_CLION_RC is its exit
# code. SB_TEST_CLION_NOISE writes warnings of the runtime before the version line (to both outputs),
# SB_TEST_CLION_NOLINE leaves the version line out, SB_TEST_CLION_SLEEP waits that many seconds first.
[System.IO.File]::WriteAllLines((Join-Path $Stubs 'clion.cmd'), [string[]]@(
    '@echo off'
    'if defined SB_TEST_CLION_SLEEP "%SystemRoot%\System32\ping.exe" -n %SB_TEST_CLION_SLEEP% 127.0.0.1 >nul'
    'if defined SB_TEST_CLION_RC exit /b %SB_TEST_CLION_RC%'
    'if defined SB_TEST_CLION_NOISE echo OpenJDK 64-Bit Server VM warning: Sharing is only supported 1>&2'
    'if defined SB_TEST_CLION_NOISE echo 2026-01-01 00:00:00,000 [ 100] WARN - #c.i.o.u.SystemInfo - test'
    'if defined SB_TEST_CLION_NOLINE goto build'
    'if defined SB_TEST_CLION_VERSION (echo CLion %SB_TEST_CLION_VERSION%) else (echo CLion 9.9.9)'
    ':build'
    'echo Build #CL-999.1, built on January 1, 2026'
    'exit /b 0'
), [System.Text.Encoding]::ASCII)
$BaseEnv.SB_SETUP_FAKE_CLION_PROGRAM = Join-Path $Stubs 'clion.cmd'
foreach ($key in @('SB_TEST_CLION_NOISE', 'SB_TEST_CLION_NOLINE', 'SB_TEST_CLION_SLEEP',
                   'SB_SETUP_FAKE_CLION_TIMEOUT')) {
    $BaseEnv[$key] = $null
}
# runas.cmd instead of the MCUXpresso installer with administrator rights: writes its argument to SB_TEST_LOG and
# copies the installed IDE of the fixtures (SB_TEST_MCUX_TEMPLATE) to SB_SETUP_FAKE_MCUXPRESSO_BASE, unless
# SB_TEST_RUNAS_RC is set (an installer that installs nothing)
[System.IO.File]::WriteAllLines((Join-Path $Stubs 'runas.cmd'), [string[]]@(
    '@echo off'
    '>>"%SB_TEST_LOG%" echo runas %~nx1 in %~dp1'
    'if defined SB_TEST_RUNAS_RC exit /b %SB_TEST_RUNAS_RC%'
    'xcopy /e /i /q "%SB_TEST_MCUX_TEMPLATE%" "%SB_SETUP_FAKE_MCUXPRESSO_BASE%\MCUXpressoIDE_9.9.99" >nul'
    'exit /b 0'
), [System.Text.Encoding]::ASCII)
$BaseEnv.SB_SETUP_FAKE_RUNAS = Join-Path $Stubs 'runas.cmd'
# mcux.cmd instead of mcuxpressoidec.exe: writes its arguments to SB_TEST_LOG. -import <dir> adds the project of
# <dir>\.project to the workspace of -data (the folder of Eclipse in .metadata) and to projects.txt there;
# -cleanBuild <p/c> prints the result line of CDT (SB_TEST_MCUX_RESULT instead of 0 errors). SB_TEST_MCUX_REWRITE
# appends a line to the .cproject of each project as the IDE rewrites them, SB_TEST_MCUX_DIRTY writes stray.txt into
# each project at a build, SB_TEST_MCUX_SLEEP waits that many seconds first, SB_TEST_MCUX_RC is its exit code.
[System.IO.File]::WriteAllLines((Join-Path $Stubs 'mcux.cmd'), [string[]]@(
    '@echo off'
    'setlocal'
    '>>"%SB_TEST_LOG%" echo mcux %*'
    'if defined SB_TEST_MCUX_SLEEP "%SystemRoot%\System32\ping.exe" -n %SB_TEST_MCUX_SLEEP% 127.0.0.1 >nul'
    ':next'
    'if "%~1"=="" goto done'
    'if "%~1"=="-data" set "WS=%~2"'
    'if "%~1"=="-import" call :import "%~2"'
    'if "%~1"=="-cleanBuild" call :build "%~2"'
    'shift'
    'goto next'
    ':import'
    'set "NAME="'
    'for /f "usebackq tokens=2 delims=<>" %%n in ("%~1\.project") do if not defined NAME set "NAME=%%n"'
    'mkdir "%WS%\.metadata\.plugins\org.eclipse.core.resources\.projects\%NAME%" 2>nul'
    '>>"%WS%\projects.txt" echo %~1'
    'echo imported %NAME%'
    'call :rewrite "%~1"'
    'goto :eof'
    ':build'
    'echo **** Clean-only build of configuration %~1 ****'
    'if defined SB_TEST_MCUX_RESULT goto result'
    'echo Build Finished. 0 errors, 0 warnings. (took 1s)'
    'goto built'
    ':result'
    'echo %SB_TEST_MCUX_RESULT%'
    ':built'
    'for /f "usebackq delims=" %%p in ("%WS%\projects.txt") do ('
    '    call :rewrite "%%p"'
    '    if defined SB_TEST_MCUX_DIRTY echo stray>"%%p\stray.txt"'
    ')'
    'goto :eof'
    ':rewrite'
    'if defined SB_TEST_MCUX_REWRITE >>"%~1\.cproject" echo ^<!-- rewritten by the IDE --^>'
    'goto :eof'
    ':done'
    'if defined SB_TEST_MCUX_RC exit /b %SB_TEST_MCUX_RC%'
    'exit /b 0'
), [System.Text.Encoding]::ASCII)
$BaseEnv.SB_SETUP_FAKE_MCUXPRESSO_PROGRAM = Join-Path $Stubs 'mcux.cmd'
foreach ($key in @('SB_TEST_MCUX_RESULT', 'SB_TEST_MCUX_REWRITE', 'SB_TEST_MCUX_DIRTY', 'SB_TEST_MCUX_SLEEP',
                   'SB_TEST_MCUX_RC', 'SB_SETUP_FAKE_MCUXPRESSO_TIMEOUT')) {
    $BaseEnv[$key] = $null
}
$BaseEnv.SB_SETUP_FAKE_MCUXPRESSO_BASE = 'C:\nonexistent-sb-setup-test\nxp'
$BaseEnv.SB_SETUP_FAKE_MCUXPRESSO_FREE_KB = [string](50 * 1024 * 1024)
$BaseEnv.SB_TEST_RUNAS_RC = $null
$BaseEnv.SB_TEST_CLION_RC = $null
$BaseEnv.SB_TEST_CLION_VERSION = $null
$BaseEnv.SB_TEST_NO_COMPILE_COMMANDS = $null
$BaseEnv.SB_SETUP_FAKE_USB_DEVICES = 'none'
$BaseEnv.SB_SETUP_FAKE_OPENOCD_BASE_URL = $Nowhere
$BaseEnv.SB_SETUP_FAKE_VSCODE_BASE_URL = $Nowhere
$BaseEnv.SB_SETUP_FAKE_VSCODE_EXT_BASE_URL = $Nowhere
$BaseEnv.SB_TEST_VSCODE_COMMIT = $null
$BaseEnv.SB_SETUP_FAKE_CLION_BASE_URL = $Nowhere
$BaseEnv.SB_TEST_OPENOCD_RC = $null
$BaseEnv.SB_TEST_GDB_RC = $null
$BaseEnv.SB_TEST_PROBE_RC = $null
$BaseEnv.SB_TEST_CMAKE_SLEEP = $null
$BaseEnv.SB_TEST_CMAKE_NOCTRL = $null
$BaseEnv.SB_TEST_CMAKE_ORPHAN = $null

function Write-Pass {
    $script:Passed++
    [Console]::Out.WriteLine("PASS  $script:Case")
}

function Write-Fail([string]$Text) {
    $script:Failed++
    $FailedDirs.Add($script:Dir)
    [Console]::Out.WriteLine("FAIL  ${script:Case}: $Text")
    if ($script:Out -ne '' -and (Test-Path -LiteralPath $script:Out)) {
        Get-Content -LiteralPath $script:Out -Tail 15 | ForEach-Object { [Console]::Out.WriteLine("      | $_") }
    }
}

function Write-Skip([string]$Text) {
    $script:Skipped++
    [Console]::Out.WriteLine("SKIP  ${script:Case}: $Text")
}

# Notes the folder <dir> of a test and the files next to it (outputs, cmake log, USB list) as created by the run;
# called before the folder is created. A test name with \ or / gives a folder in a new folder: that one too.
function Add-CaseDir([string]$Dir) {
    $top = Join-Path $Work ($Dir.Substring($Work.Length + 1) -split '[\\/]')[0]
    if ($top -ne $Dir -and -not (Test-Path -LiteralPath $top)) {
        $Created.Add($top)
    }
    foreach ($suffix in @('', '.out', '.starter.out', '.cmake.log', '.usb.txt')) {
        $Created.Add("$Dir$suffix")
    }
}

# Starts a test if its name matches the pattern: a new folder "<n> <name> with space ä" with a copy of the setup
# script and its starter
function Start-Case([string]$Name) {
    $script:Number++
    if ($Name -notlike $Pattern) {
        return $false
    }
    $script:Case = $Name
    $script:Dir = Join-Path $Work ('{0:d2} {1} with space ä' -f $script:Number, $Name.Replace(' ', '-'))
    Add-CaseDir $script:Dir
    $null = New-Item -ItemType Directory -Force -Path $script:Dir
    Copy-Item -LiteralPath $Setup, $Starter -Destination $script:Dir
    $script:Out = "$script:Dir.out"
    return $true
}

# Runs <psi> with the hooks of BaseEnv and <extra>; output in Out and Output, exit code in Rc
function Invoke-Case([System.Diagnostics.ProcessStartInfo]$Psi, [string]$InputText, [hashtable]$Extra) {
    $Psi.UseShellExecute = $false
    $Psi.RedirectStandardInput = $true
    $Psi.RedirectStandardOutput = $true
    $Psi.RedirectStandardError = $true
    $Psi.WorkingDirectory = $script:Dir
    $Psi.Environment['SB_TEST_LOG'] = "$script:Dir.cmake.log"
    foreach ($table in @($BaseEnv, $Extra)) {
        foreach ($key in $table.Keys) {
            if ($null -eq $table[$key]) {
                $null = $Psi.Environment.Remove($key)
            } else {
                $Psi.Environment[$key] = $table[$key]
            }
        }
    }
    $process = [System.Diagnostics.Process]::Start($Psi)
    $stdout = $process.StandardOutput.ReadToEndAsync()
    $stderr = $process.StandardError.ReadToEndAsync()
    $process.StandardInput.Write($InputText)
    $process.StandardInput.Close()
    $process.WaitForExit()
    $script:Output = $stdout.Result + $stderr.Result
    [System.IO.File]::WriteAllText($script:Out, $script:Output)
    $script:Rc = $process.ExitCode
}

# Runs the copy of the script in Dir with <arguments>; <extra> are more environment variables
function Invoke-Setup([string[]]$Arguments, [hashtable]$Extra = @{}, [string]$InputText = '') {
    $psi = [System.Diagnostics.ProcessStartInfo]::new($Pwsh)
    foreach ($arg in @('-NoProfile', '-File', (Join-Path $script:Dir 'selfbus-setup.ps1')) + $Arguments) {
        $psi.ArgumentList.Add($arg)
    }
    Invoke-Case $psi $InputText $Extra
}

# Runs the copy of the starter in Dir with cmd.exe, <arguments> without quotes. The running pwsh comes first in
# PATH, unless <extra> sets PATH.
function Invoke-Starter([string]$Arguments, [hashtable]$Extra = @{}) {
    if (-not $Extra.ContainsKey('PATH')) {
        $Extra = $Extra.Clone()
        $Extra.PATH = "$(Split-Path -Parent $Pwsh);$($BaseEnv.PATH)"
    }
    $psi = [System.Diagnostics.ProcessStartInfo]::new($env:ComSpec)
    $psi.Arguments = '/d /s /c ""' + (Join-Path $script:Dir 'selfbus-setup.cmd') + '" ' + $Arguments + '"'
    Invoke-Case $psi '' $Extra
}

function Test-Output([string]$Text) {
    return $script:Output.Contains($Text)
}

# True if where.exe in the starter wrote a message (English or German Windows): it may only give paths
function Test-WhereOutput {
    return $script:Output -match 'pattern|Muster|INFO:|INFORMATION:|ERROR:|FEHLER:'
}

function Test-Log([string]$Text) {
    $log = Join-Path $script:Dir 'setup.log'
    return ((Test-Path -LiteralPath $log) -and [System.IO.File]::ReadAllText($log).Contains($Text))
}

function Test-FileLine([string]$File, [string]$Line) {
    return ((Test-Path -LiteralPath $File) -and ([System.IO.File]::ReadAllLines($File) -ccontains $Line))
}

function Assert-Expect([int]$ExpectedRc, [string]$Text) {
    if ($script:Rc -ne $ExpectedRc) {
        Write-Fail "exit code $script:Rc, expected $ExpectedRc"
    } elseif ($Text -ne '' -and -not (Test-Output $Text)) {
        Write-Fail "output lacks '$Text'"
    } else {
        Write-Pass
    }
}

# Files in Dir besides the script and the starter, sorted
function Get-FilesInDir {
    return (@(Get-ChildItem -LiteralPath $script:Dir -Force -Name |
              Where-Object { $_ -notin @('selfbus-setup.ps1', 'selfbus-setup.cmd') } | Sort-Object) -join ' ')
}

function Get-Sha256([string]$File) {
    return (Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash.ToLowerInvariant()
}

# file:// URL of a local folder
function Get-FileUrl([string]$Path) {
    return 'file:///' + $Path.Replace('\', '/').Replace(' ', '%20')
}

# A ZIP <zip> of the folder <dir>, without the folder itself
function New-Zip([string]$Dir, [string]$Zip) {
    [System.IO.Compression.ZipFile]::CreateFromDirectory($Dir, $Zip)
}

function New-TextFile([string]$File, [string]$Text) {
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $File)
    [System.IO.File]::WriteAllText($File, $Text)
}

# Library and apps repositories (branch work), the ZIPs of the tools and their pins; once for all tests
$Fix = Join-Path $Work 'fixtures ä'
$FixLib = Join-Path $Fix 'lib'
$FixApps = Join-Path $Fix 'apps'
$FixSdk = Join-Path $Fix 'pico sdk'
# curl.exe opens a file:// path in the code page of Windows, so the ZIPs are in a folder without umlaut
$FixZips = Join-Path $Work 'fixture zips'
$FixZipsUrl = Get-FileUrl $FixZips
$FixPwsh = Join-Path $Work 'fixture pwsh'
$Created.AddRange([string[]]@($Fix, $FixZips, $FixPwsh))
$FixVsix = Join-Path $FixZips 'vsix'
$FixVscodeCommit = '0123456789abcdef0123456789abcdef01234567'
$FixMcuxInstaller = Join-Path $Fix 'mcuxpresso\MCUXpressoIDE_9.9.99.exe'
$FixMcuxIde = Join-Path $Fix 'mcuxpresso\MCUXpressoIDE_9.9.99'
$FixReady = $false

# A folder <dir> as the MCUXpresso installer leaves it, the product plugin says MCUXpresso IDE v<version>
# (e.g. '9.9 [Build 99]')
function New-McuxInstall([string]$Dir, [string]$Version) {
    New-TextFile "$Dir\ide\mcuxpressoidec.exe" 'test mcuxpressoidec'
    New-TextFile "$Dir\ide\mcuxpressoide.exe" 'test mcuxpressoide'
    New-TextFile "$Dir\unins000.exe" 'test uninstaller'
    $src = Join-Path $Work ("plugin " + [guid]::NewGuid().ToString('N'))
    $Created.Add($src)
    New-TextFile "$src\about.mappings" "0=MCUXpresso IDE v$Version [2026-01-01]`n"
    $null = New-Item -ItemType Directory -Force -Path "$Dir\ide\plugins"
    New-Zip $src "$Dir\ide\plugins\com.nxp.mcuxpresso.ide_9.9.0.202601010000.jar"
}

function New-Fixtures {
    if ($script:FixReady) {
        return
    }
    $src = Join-Path $Fix 'zip sources'
    New-TextFile "$src\cmake\cmake-9.9.9-windows-x86_64\bin\cmake.exe" 'test cmake'
    New-TextFile "$src\arm\arm-gnu-toolchain-14.2.rel1-mingw-w64-x86_64-arm-none-eabi\bin\arm-none-eabi-gcc.exe" 'gcc'
    New-TextFile "$src\arm\arm-gnu-toolchain-14.2.rel1-mingw-w64-x86_64-arm-none-eabi\bin\arm-none-eabi-gdb.exe" 'gdb'
    New-TextFile "$src\openocd\xpack-openocd-0.12.0-7\bin\openocd.exe" 'test openocd'
    New-TextFile "$src\openocd\xpack-openocd-0.12.0-7\openocd\scripts\target\rp2350.cfg" "# test`n"
    New-TextFile "$src\openocd\xpack-openocd-0.12.0-7\openocd\scripts\target\lpc11xx.cfg" "# test`n"
    New-TextFile "$src\ninja\ninja.exe" 'test ninja'
    $null = New-Item -ItemType Directory -Force -Path $FixZips
    New-Zip "$src\cmake" "$FixZips\cmake-9.9.9-windows-x86_64.zip"
    New-Zip "$src\arm" "$FixZips\arm-test-14.2.rel1.zip"
    New-Zip "$src\ninja" "$FixZips\ninja-win.zip"
    New-TextFile "$FixZips\MinGit-2.56.1.2-64-bit.zip" 'not the MinGit of the pin'
    # picotool as in the release of pico-sdk-tools: a folder picotool\ at the top of the ZIP
    New-TextFile "$src\picotool\picotool\picotool.exe" 'test picotool'
    New-TextFile "$src\picotool\picotool\picotoolConfig.cmake" "# test`n"
    New-Zip "$src\picotool" "$FixZips\picotool-2.2.0-x64-win.zip"
    New-Zip "$src\openocd" "$FixZips\xpack-openocd-0.12.0-7-win32-x64.zip"
    # VS Code 1.99.0 as in its ZIP (Code.exe and bin\code.cmd at the top). The stub code.cmd answers --version with
    # version, commit (SB_TEST_VSCODE_COMMIT if set) and architecture; everything else needs the folder data\ of the
    # portable mode. It lists and installs the extensions in data\extensions.txt (a VSIX of the fixtures is the line
    # <id>@<version>; test.main only after test.dep) and writes the arguments of a start and ARM_TOOLCHAIN_PATH to
    # data\start.log.
    New-TextFile "$src\vscode\Code.exe" 'test code'
    New-TextFile "$src\vscode\bin\code.cmd" ((@(
        '@echo off'
        'setlocal'
        'set "SB_ROOT=%~dp0.."'
        'if "%~1"=="--version" goto version'
        'if not exist "%SB_ROOT%\data\" goto noportable'
        'if "%~1"=="--list-extensions" goto list'
        'if "%~1"=="--install-extension" goto install'
        '>>"%SB_ROOT%\data\start.log" echo start %*'
        '>>"%SB_ROOT%\data\start.log" echo env ARM_TOOLCHAIN_PATH=%ARM_TOOLCHAIN_PATH%'
        'exit /b 0'
        ':version'
        'echo 1.99.0'
        'if defined SB_TEST_VSCODE_COMMIT (echo %SB_TEST_VSCODE_COMMIT%) else (echo ' + $FixVscodeCommit + ')'
        'echo x64'
        'exit /b 0'
        ':noportable'
        'echo not in portable mode: no data folder 1>&2'
        'exit /b 3'
        ':list'
        'if exist "%SB_ROOT%\data\extensions.txt" type "%SB_ROOT%\data\extensions.txt"'
        'exit /b 0'
        ':install'
        'findstr /x /c:"test.main@2.0.0" "%~2" >nul || goto add'
        'findstr /x /c:"test.dep@1.0.0" "%SB_ROOT%\data\extensions.txt" >nul 2>nul || goto nodep'
        ':add'
        'type "%~2" >> "%SB_ROOT%\data\extensions.txt"'
        'echo Extension was successfully installed.'
        'exit /b 0'
        ':nodep'
        'echo test.main needs test.dep 1>&2'
        'exit /b 1'
    ) -join "`r`n") + "`r`n")
    New-Zip "$src\vscode" "$FixZips\VSCode-win32-x64-1.99.0.zip"
    New-TextFile "$FixVsix\test.dep-1.0.0.vsix" "test.dep@1.0.0`r`n"
    New-TextFile "$FixVsix\test.main-2.0.0.vsix" "test.main@2.0.0`r`n"
    # CLion 9.9.9 as in its ZIP (bin\clion64.exe and bin\clion.bat at the top; clion.bat runs as the stub clion.cmd)
    New-TextFile "$src\clion\bin\clion64.exe" 'test clion'
    New-TextFile "$src\clion\bin\clion.bat" 'test clion'
    New-TextFile "$src\clion\product-info.json" "{`"name`": `"CLion`", `"version`": `"9.9.9`"}`n"
    New-Zip "$src\clion" "$FixZips\CLion-9.9.9.win.zip"
    # MCUXpresso IDE 9.9.99: the installer is a text file, the installed IDE a folder as NXP's installer leaves it
    # (ide\mcuxpressoidec.exe, the product plugin with its version in about.mappings, the uninstaller); the stub
    # runas.cmd copies it to SB_SETUP_FAKE_MCUXPRESSO_BASE as the installer would
    New-TextFile $FixMcuxInstaller "test installer of the MCUXpresso IDE`r`n"
    New-McuxInstall $FixMcuxIde '9.9 [Build 99]'
    # Eclipse projects of the MCUXpresso workspace, as in the library and the apps
    foreach ($pair in @(@("$FixLib\sblib", 'sblib'), @("$FixLib\vendor\CMSIS_CORE_LPC11xx", 'CMSIS_CORE_LPC11xx'),
                        @("$FixLib\logging", 'logger'), @("$FixApps\actuators\outputs\out8-bcu1", 'out8-bcu1'))) {
        New-TextFile "$($pair[0])\.project" ("<?xml version=`"1.0`" encoding=`"UTF-8`"?>`n<projectDescription>`n" +
                                              "<name>$($pair[1])</name>`n</projectDescription>`n")
        New-TextFile "$($pair[0])\.cproject" "<?xml version=`"1.0`" encoding=`"UTF-8`"?>`n<cproject/>`n"
    }
    # Pico SDK: a repository with the tag 2.2.0
    New-TextFile "$FixSdk\pico_sdk_init.cmake" "# test`n"
    & git -C $FixSdk @Git init -q
    & git -C $FixSdk @Git add -A
    & git -C $FixSdk @Git commit -q -m sdk
    & git -C $FixSdk @Git tag 2.2.0
    $sdkHash = & git -C $FixSdk rev-parse HEAD
    $pins = @(
        '# test pins'
        'ARM_GNU_VERSION=14.2.rel1'
        'ARM_GNU_BASE_URL=https://example.invalid/14.2.rel1'
        'ARM_GNU_WINDOWS_X86_64_FILE=arm-test-14.2.rel1.zip'
        "ARM_GNU_WINDOWS_X86_64_SHA256=$(Get-Sha256 "$FixZips\arm-test-14.2.rel1.zip")"
        'NINJA_VERSION=1.12.1'
        'NINJA_BASE_URL=https://example.invalid/v1.12.1'
        'NINJA_WINDOWS_X86_64_FILE=ninja-win.zip'
        "NINJA_WINDOWS_X86_64_SHA256=$(Get-Sha256 "$FixZips\ninja-win.zip")"
        'CMAKE_VERSION=9.9.9'
        'CMAKE_BASE_URL=https://example.invalid/v9.9.9'
        'CMAKE_WINDOWS_X86_64_FILE=cmake-9.9.9-windows-x86_64.zip'
        "CMAKE_WINDOWS_X86_64_SHA256=$(Get-Sha256 "$FixZips\cmake-9.9.9-windows-x86_64.zip")"
        'PICO_SDK_VERSION=2.2.0'
        "PICO_SDK_COMMIT=$sdkHash"
        'PICO_SDK_GIT_URL=https://example.invalid/pico-sdk.git'
        'PICOTOOL_VERSION=2.2.0'
        'PICOTOOL_BASE_URL=https://example.invalid/v2.2.0-0'
        'PICOTOOL_WINDOWS_X86_64_FILE=picotool-2.2.0-x64-win.zip'
        "PICOTOOL_WINDOWS_X86_64_SHA256=$(Get-Sha256 "$FixZips\picotool-2.2.0-x64-win.zip")"
        'OPENOCD_VERSION=0.12.0-7'
        'OPENOCD_BASE_URL=https://example.invalid/v0.12.0-7'
        'OPENOCD_WINDOWS_X86_64_FILE=xpack-openocd-0.12.0-7-win32-x64.zip'
        "OPENOCD_WINDOWS_X86_64_SHA256=$(Get-Sha256 "$FixZips\xpack-openocd-0.12.0-7-win32-x64.zip")"
        'VSCODE_VERSION=1.99.0'
        "VSCODE_COMMIT=$FixVscodeCommit"
        "VSCODE_BASE_URL=https://example.invalid/stable/$FixVscodeCommit"
        'VSCODE_WINDOWS_X86_64_FILE=VSCode-win32-x64-1.99.0.zip'
        "VSCODE_WINDOWS_X86_64_SHA256=$(Get-Sha256 "$FixZips\VSCode-win32-x64-1.99.0.zip")"
        'VSCODE_EXTENSIONS=DEP MAIN'
        'VSCODE_EXT_DEP_ID=test.dep'
        'VSCODE_EXT_DEP_VERSION=1.0.0'
        'VSCODE_EXT_DEP_BASE_URL=https://example.invalid/dep/1.0.0'
        'VSCODE_EXT_DEP_WINDOWS_X86_64_FILE=test.dep-1.0.0.vsix'
        "VSCODE_EXT_DEP_WINDOWS_X86_64_SHA256=$(Get-Sha256 "$FixVsix\test.dep-1.0.0.vsix")"
        'VSCODE_EXT_MAIN_ID=test.main'
        'VSCODE_EXT_MAIN_VERSION=2.0.0'
        'VSCODE_EXT_MAIN_BASE_URL=https://example.invalid/main/2.0.0'
        'VSCODE_EXT_MAIN_WINDOWS_X86_64_FILE=test.main-2.0.0.vsix'
        "VSCODE_EXT_MAIN_WINDOWS_X86_64_SHA256=$(Get-Sha256 "$FixVsix\test.main-2.0.0.vsix")"
        'VSCODE_EXT_MAIN_DEPENDS=DEP'
        'CLION_VERSION=9.9.9'
        'CLION_BASE_URL=https://example.invalid/cpp'
        'CLION_WINDOWS_X86_64_FILE=CLion-9.9.9.win.zip'
        "CLION_WINDOWS_X86_64_SHA256=$(Get-Sha256 "$FixZips\CLion-9.9.9.win.zip")"
        'MCUXPRESSO_VERSION=9.9.99'
        'MCUXPRESSO_WINDOWS_X86_64_FILE=MCUXpressoIDE_9.9.99.exe'
        "MCUXPRESSO_WINDOWS_X86_64_SHA256=$(Get-Sha256 $FixMcuxInstaller)"
        "MCUXPRESSO_WINDOWS_X86_64_SIZE=$((Get-Item -LiteralPath $FixMcuxInstaller).Length)"
    )
    New-TextFile "$FixLib\script\tool-pins.txt" (($pins -join "`n") + "`n")
    New-TextFile "$FixLib\script\build-lpc.cmake" "# test`n"
    # Build folders are ignored as in the repositories
    New-TextFile "$FixLib\.gitignore" "cmake-build/`n"
    New-TextFile "$FixLib\openocd\sbdap_pico2.cfg" "# test`n"
    New-TextFile "$FixLib\openocd\sbdap_lpc1115.cfg" "# test`n"
    New-TextFile "$FixLib\examples\rp2350-smoke\CMakePresets.json" "{}`n"
    New-TextFile "$FixLib\examples\rp2350-knx-bcu1\CMakePresets.json" "{}`n"
    & git -C $FixLib @Git init -q
    & git -C $FixLib @Git add -A
    & git -C $FixLib @Git commit -q -m lib
    & git -C $FixLib @Git branch -q work
    New-TextFile "$FixApps\actuators\outputs\out8-bcu1\CMakePresets.json" "{}`n"
    New-TextFile "$FixApps\.gitignore" "cmake-build/`n"
    & git -C $FixApps @Git init -q
    & git -C $FixApps @Git add -A
    & git -C $FixApps @Git commit -q -m apps
    & git -C $FixApps @Git branch -q work
    $script:FixReady = $true
}

# Options of the profile custom with the fixture repositories and --ide <ide> (empty: no --ide, step 5 asks)
function Get-CustomArgs([string]$Ide = 'none') {
    New-Fixtures
    $custom = @('--profile', 'custom', '--lib-url', $FixLib, '--lib-branch', 'work', '--apps-url', $FixApps,
                '--apps-branch', 'work')
    if ($Ide -ne '') {
        $custom += @('--ide', $Ide)
    }
    return $custom
}

# Hooks of a run that downloads the tools from the fixture ZIPs
$ZipEnv = @{
    SB_SETUP_FAKE_CMAKE_VERSION = 'none'
    SB_SETUP_FAKE_CMAKE_BASE_URL = $FixZipsUrl
    SB_SETUP_FAKE_ARM_GNU_BASE_URL = $FixZipsUrl
    SB_SETUP_FAKE_NINJA_BASE_URL = $FixZipsUrl
    SB_SETUP_FAKE_PICOTOOL_BASE_URL = $FixZipsUrl
    SB_SETUP_FAKE_PICO_SDK_GIT_URL = $FixSdk
    SB_SETUP_FAKE_OPENOCD_BASE_URL = $FixZipsUrl
    SB_SETUP_FAKE_VSCODE_BASE_URL = $FixZipsUrl
    SB_SETUP_FAKE_VSCODE_EXT_BASE_URL = (Get-FileUrl $FixVsix)
    SB_SETUP_FAKE_CLION_BASE_URL = $FixZipsUrl
}
# The same for the build check: the CMake in PATH is the stub cmake.cmd, the CMake of the ZIP does not run
$BuildEnv = $ZipEnv.Clone()
$BuildEnv.SB_SETUP_FAKE_CMAKE_VERSION = '3.28.3'

function Get-LibDir {
    return (Join-Path $script:Dir 'repos\software-arm-lib')
}

# Replaces the line KEY=... in the tool-pins.txt of the cloned library
function Set-LibPin([string]$Key, [string]$Value) {
    $file = Join-Path (Get-LibDir) 'script\tool-pins.txt'
    $lines = [System.IO.File]::ReadAllLines($file) | ForEach-Object {
        if ($_.StartsWith("$Key=")) {
            "$Key=$Value"
        } else {
            $_
        }
    }
    [System.IO.File]::WriteAllText($file, (($lines -join "`n") + "`n"))
}

# The portable PowerShell for the starter: a ZIP of the running pwsh, named and hashed as the pin of the starter
function New-PwshFixture {
    if (Test-Path -LiteralPath $FixPwsh) {
        return
    }
    $null = New-Item -ItemType Directory -Force -Path $FixPwsh
    [System.IO.Compression.ZipFile]::CreateFromDirectory($PSHOME, "$FixPwsh\PowerShell-7.6.11-win-x64.zip",
                                                         [System.IO.Compression.CompressionLevel]::NoCompression,
                                                         $false)
}

# Sets the SHA-256 of the pwsh pin in the copy of the starter in Dir
function Set-StarterHash([string]$Sha256) {
    $file = Join-Path $script:Dir 'selfbus-setup.cmd'
    $text = [System.IO.File]::ReadAllText($file) -replace 'set "SB_PWSH_SHA256=[0-9a-f]*"',
                                                          "set `"SB_PWSH_SHA256=$Sha256`""
    [System.IO.File]::WriteAllText($file, $text)
}

# The JSON file <file> as hashtables, $null if it is missing or not valid JSON
function Read-Json([string]$File) {
    try {
        return ([System.IO.File]::ReadAllText($File) | ConvertFrom-Json -AsHashtable)
    } catch {
        return $null
    }
}

# Runs <file> (a starter in workspace\) with cmd.exe as a double click would; output in Out and Output, exit code in Rc
function Invoke-Cmd([string]$File) {
    $psi = [System.Diagnostics.ProcessStartInfo]::new($env:ComSpec)
    $psi.Arguments = '/d /s /c ""' + $File + '""'
    Invoke-Case $psi '' @{}
}

# git status --short of the library and of the apps, empty if the setup changed nothing
function Get-RepoChanges {
    $lib = @(& git -C (Get-LibDir) status --short)
    $apps = @(& git -C (Join-Path $script:Dir 'repos\software-arm-incubation') status --short)
    return (($lib + $apps) -join ' ')
}

# git writes paths with umlauts in UTF-8; restored at the end
$SavedEncoding = [Console]::OutputEncoding
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
[Console]::Out.WriteLine("Work folder: $Work")

# Options and profiles
if (Start-Case 'help') {
    Invoke-Setup @('--help')
    Assert-Expect 0 '--profile <name>'
}

if (Start-Case 'unknown option') {
    Invoke-Setup @('--nonsense')
    Assert-Expect 2 'unknown option --nonsense'
}

if (Start-Case 'unknown profile') {
    Invoke-Setup @('--yes', '--dry-run', '--profile', 'other')
    Assert-Expect 2 "unknown profile 'other'"
}

if (Start-Case 'lib url only with custom') {
    Invoke-Setup @('--yes', '--dry-run', '--profile', 'forks', '--lib-url', 'C:\x')
    Assert-Expect 2 '--lib-url is only used with --profile custom'
}

if (Start-Case 'custom needs all urls with yes') {
    Invoke-Setup @('--yes', '--dry-run', '--profile', 'custom', '--lib-url', 'C:\x')
    Assert-Expect 2 'the profile custom needs --lib-branch'
}

if (Start-Case 'lib url implies custom') {
    $null = Get-CustomArgs
    Invoke-Setup @('--yes', '--dry-run', '--lib-url', $FixLib, '--lib-branch', 'work', '--apps-url', $FixApps,
                   '--apps-branch', 'work')
    Assert-Expect 0 'profile custom'
}

if (Start-Case 'default profile forks') {
    Invoke-Setup @('--yes', '--dry-run')
    Assert-Expect 0 'https://github.com/Doumanix/software-arm-lib.git (RP235x-compatibility)'
}

if (Start-Case 'profile selfbus warns') {
    Invoke-Setup @('--yes', '--dry-run', '--profile', 'selfbus')
    Assert-Expect 0 'may not contain script/build-lpc.cmake'
}

if (Start-Case 'profile selfbus warns about the pins') {
    Invoke-Setup @('--yes', '--dry-run', '--profile', 'selfbus')
    if (-not (Test-Output 'the library of the profile selfbus may not have the Windows CMake pin')) {
        Write-Fail 'no warning about the Windows CMake pin'
    } else {
        Assert-Expect 0 'the library of the profile selfbus may not have the Windows IDE pins'
    }
}

if (Start-Case 'profile darthyson warns about the pins') {
    Invoke-Setup @('--yes', '--dry-run', '--profile', 'darthyson')
    if (-not (Test-Output 'the library of the profile darthyson may not have the Windows CMake pin')) {
        Write-Fail 'no warning about the Windows CMake pin'
    } else {
        Assert-Expect 0 'the library of the profile darthyson may not have the Windows IDE pins'
    }
}

# The library of the profile forks has the pins of CMake and the IDEs
if (Start-Case 'profile forks warns not about the pins') {
    Invoke-Setup @('--yes', '--dry-run', '--profile', 'forks')
    if ((Test-Output 'may not have the Windows CMake pin') -or (Test-Output 'may not have the Windows IDE pins')) {
        Write-Fail 'warning about the pins of the profile forks'
    } else {
        Assert-Expect 0 'profile forks'
    }
}

if (Start-Case 'profile darthyson branches') {
    Invoke-Setup @('--yes', '--dry-run', '--profile', 'darthyson')
    Assert-Expect 0 'software-arm-incubation.git (dev/apps-lib-refactor)'
}

if (Start-Case 'profile darthyson warns about the submodule layout') {
    Invoke-Setup @('--yes', '--dry-run', '--profile', 'darthyson')
    Assert-Expect 0 'the apps of the profile darthyson still use the submodule layout'
}

if (Start-Case 'profile menu names the submodule layout') {
    Invoke-Setup @('--dry-run') -InputText "forks`n"
    Assert-Expect 0 ('selfbus    Selfbus upstream main (submodule layout: IDE and CMake miss the library, ' +
                     'to look at only)')
}

if (Start-Case 'interactive profile choice') {
    Invoke-Setup @('--dry-run') -InputText "selfbus`n"
    Assert-Expect 0 'https://github.com/selfbus/software-arm-lib.git (main)'
}

if (Start-Case 'interactive enter takes forks') {
    Invoke-Setup @('--dry-run') -InputText "`n"
    Assert-Expect 0 'profile forks'
}

# IDE choice
if (Start-Case 'yes takes vscode as ide') {
    Invoke-Setup @('--yes', '--dry-run')
    if ($Rc -eq 0 -and (Test-Log 'IDE (none vscode clion mcuxpresso) -> vscode (--yes)') -and
        (Test-Output '[5] plan: set up vscode as pinned in script/tool-pins.txt of the library')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'interactive ide choice') {
    Invoke-Setup @('--dry-run', '--profile', 'forks') -InputText "clion`n"
    if ($Rc -eq 0 -and (Test-Output 'IDE (none vscode clion mcuxpresso) [vscode]:') -and
        (Test-Log 'IDE (none vscode clion mcuxpresso) -> clion') -and
        (Test-Output '[5] plan: set up clion as pinned in script/tool-pins.txt of the library')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'mcuxpresso with yes stops') {
    Invoke-Setup @('--yes', '--dry-run', '--ide', 'mcuxpresso')
    Assert-Expect 2 ('ERROR: --ide mcuxpresso does not work with --yes: the download needs your NXP account, the ' +
                     'installer administrator rights (UAC) and your answer to its license; start without --yes')
}

# The IDE asked in step 5: MCUXpresso checks the space of its drive, then waits for the download; no input stops
if (Start-Case 'interactive mcuxpresso waits for its download') {
    Invoke-Setup @('--dry-run', '--profile', 'forks') -InputText "mcuxpresso`n"
    if ($Rc -eq 0 -and (Test-Log 'IDE (none vscode clion mcuxpresso) -> mcuxpresso') -and
        (Test-Output ('[5] free space on the drive of C:\nonexistent-sb-setup-test\nxp: 50 GB, 4 GB needed for the ' +
                      'MCUXpresso IDE')) -and
        (Test-Output ('[5] plan: MCUXpresso IDE: file name, size and SHA-256 come from script/tool-pins.txt of the ' +
                      'library'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'unknown ide') {
    Invoke-Setup @('--yes', '--dry-run', '--ide', 'emacs')
    Assert-Expect 2 "unknown IDE 'emacs', choose one of: none vscode clion mcuxpresso"
}

if (Start-Case 'probe check needs the debug tools') {
    Invoke-Setup @('--yes', '--dry-run', '--probe-check', '--no-debug')
    Assert-Expect 2 '--probe-check needs the debug tools, it does not work with --no-debug'
}

if (Start-Case 'probe target needs the probe check') {
    Invoke-Setup @('--yes', '--dry-run', '--probe-target', 'lpc1115')
    Assert-Expect 2 '--probe-target is only used with --probe-check'
}

if (Start-Case 'unknown probe target') {
    Invoke-Setup @('--yes', '--dry-run', '--probe-check', '--probe-target', 'lpc1768')
    Assert-Expect 2 "unknown probe target 'lpc1768', choose one of: rp2350 lpc1115"
}

if (Start-Case 'dry run plans the probe check of the target') {
    Invoke-Setup @('--yes', '--dry-run', '--probe-check', '--probe-target', 'lpc1115')
    if ($Rc -eq 0 -and (Test-Output 'probe check target: lpc1115 (openocd/sbdap_lpc1115.cfg)') -and
        (Test-Output ('[7] plan: (h) probe check of the lpc1115, openocd -f openocd/sbdap_lpc1115.cfg -c init -c ' +
                      'targets -c shutdown')) -and (Get-FilesInDir) -eq 'setup.log') {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, files: $(Get-FilesInDir)"
    }
}

if (Start-Case 'ide and debug tools named in a dry run') {
    Invoke-Setup @('--yes', '--dry-run', '--ide', 'none')
    if ($Rc -eq 0 -and (Test-Output '[5] IDE: none (--ide none); use selfbus-env.ps1 or selfbus-env.cmd') -and
        (Test-Output '[6] plan: download the OpenOCD pinned in script/tool-pins.txt of the library to tools\') -and
        (Test-Output '[6] plan: look for a plugged in probe with WinUSB or HID (only read, nothing installed)') -and
        (Test-Output '[4] plan: clone the Pico SDK and download picotool as pinned in script/tool-pins.txt')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'stop-after needs a step') {
    Invoke-Setup @('--yes', '--dry-run', '--stop-after', '4b')
    Assert-Expect 2 '--stop-after needs a step 0 to 7'
}

# Windows version, architecture, space, network, long paths
if (Start-Case 'windows 11 supported') {
    Invoke-Setup @('--yes', '--dry-run', '--stop-after', '0')
    Assert-Expect 0 '[0] Windows 11 (build 26100): supported'
}

if (Start-Case 'windows 10 stops with yes') {
    Invoke-Setup @('--yes', '--dry-run', '--stop-after', '0') @{ SB_SETUP_FAKE_WINDOWS_BUILD = '19045' }
    if ($Rc -eq 2 -and (Test-Output 'Windows 10 (build 19045) is not tested, only Windows 11 is') -and
        (Test-Output 'stopped on a Windows version that is not tested')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'windows 10 with force-distro') {
    Invoke-Setup @('--yes', '--dry-run', '--stop-after', '0', '--force-distro') @{
        SB_SETUP_FAKE_WINDOWS_BUILD = '19045'
    }
    Assert-Expect 0 'continuing because of --force-distro'
}

if (Start-Case 'windows 10 interactive yes') {
    Invoke-Setup @('--dry-run', '--stop-after', '0') @{ SB_SETUP_FAKE_WINDOWS_BUILD = '19045' } "y`n"
    Assert-Expect 0 '[0] architecture x64: supported'
}

if (Start-Case 'windows 10 without an answer stops') {
    Invoke-Setup @('--dry-run', '--stop-after', '0') @{ SB_SETUP_FAKE_WINDOWS_BUILD = '19045' }
    if ($Rc -eq 2 -and (Test-Output 'no answer, taken as no')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'arm64 stops') {
    Invoke-Setup @('--yes', '--dry-run') @{ SB_SETUP_ARCH = 'Arm64' }
    Assert-Expect 2 'architecture ARM64 is not supported'
}

if (Start-Case 'too little space') {
    Invoke-Setup @('--yes', '--stop-after', '0') @{ SB_SETUP_FAKE_FREE_KB = [string](3 * 1024 * 1024) }
    Assert-Expect 2 'only 3 GB free'
}

if (Start-Case 'too little space in a dry run') {
    Invoke-Setup @('--yes', '--dry-run', '--stop-after', '0') @{ SB_SETUP_FAKE_FREE_KB = [string](3 * 1024 * 1024) }
    Assert-Expect 0 'the setup would stop here'
}

if (Start-Case 'little space warns') {
    Invoke-Setup @('--yes', '--dry-run', '--stop-after', '0', '--ide', 'none') @{
        SB_SETUP_FAKE_FREE_KB = [string](8 * 1024 * 1024)
    }
    Assert-Expect 0 'WARNING: less than 10 GB free'
}

# Minimum and warning by IDE (GB); --yes without --ide is vscode. Just below the minimum the setup stops, just below the
# warning it names the minimum of the IDE and warns.
foreach ($limit in @(@('none', 4, 10, 'without an IDE'), @('vscode', 6, 12, 'with VS Code'),
                     @('clion', 14, 20, 'with CLion'), @('default', 6, 12, 'with VS Code'))) {
    if (Start-Case "space limits with ide $($limit[0]) are $($limit[1]) and $($limit[2]) GB") {
        $ideArgs = @('--yes', '--stop-after', '0')
        if ($limit[0] -ne 'default') {
            $ideArgs += @('--ide', $limit[0])
        }
        Invoke-Setup $ideArgs @{ SB_SETUP_FAKE_FREE_KB = [string]($limit[1] * 1024 * 1024 - 1) }
        $stopRc = $Rc
        $stopped = Test-Output "ERROR: only $($limit[1] - 1) GB free in $Dir, $($limit[1]) GB are needed"
        Invoke-Setup $ideArgs @{ SB_SETUP_FAKE_FREE_KB = [string]($limit[2] * 1024 * 1024 - 1) }
        if ($stopRc -eq 2 -and $stopped -and $Rc -eq 0 -and
            (Test-Output "[0] free space: $($limit[2] - 1) GB, $($limit[1]) GB needed $($limit[3])") -and
            (Test-Output "WARNING: less than $($limit[2]) GB free")) {
            Write-Pass
        } else {
            Write-Fail "rc $stopRc and $Rc"
        }
    }
}

if (Start-Case 'no network with forks') {
    Invoke-Setup @('--yes', '--dry-run') @{ SB_SETUP_FAKE_NET = 'fail' }
    Assert-Expect 2 'github.com is not reachable'
}

if (Start-Case 'no network with local custom') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--dry-run') + $custom) @{ SB_SETUP_FAKE_NET = 'fail' }
    Assert-Expect 0 'the local repositories of the profile custom do not need it'
}

# arm-none-eabi-gcc cannot open a file at 260 characters (MAX_PATH with its terminating null) also with
# LongPathsEnabled=1; the longest file of an out8-bcu1 build has 220 characters plus the folder path twice. So a
# folder path above 19 characters is named as a risk with long paths off and on (every test folder is longer).
$LongFolderLimit = 19
$LongFolderWarning = "WARNING: the folder path is longer than $LongFolderLimit characters"
foreach ($longPaths in @(@{ Value = '0'; Text = 'off (LongPathsEnabled=0, not changed)' },
                         @{ Value = '1'; Text = 'enabled (LongPathsEnabled=1)' })) {
    if (Start-Case "long paths $($longPaths.Value) warns about a long folder path") {
        Invoke-Setup @('--yes', '--dry-run', '--stop-after', '0') @{ SB_SETUP_FAKE_LONG_PATHS = $longPaths.Value }
        if ($Rc -eq 0 -and (Test-Output "[0] long paths: $($longPaths.Text)") -and
            (Test-Log "[0] folder path: $($Dir.Length) characters") -and $Dir.Length -gt $LongFolderLimit -and
            (Test-Output $LongFolderWarning)) {
            Write-Pass
        } else {
            Write-Fail "rc $Rc"
        }
    }
}

# Folders in the work folder with exactly LongFolderLimit characters (no warning) and one more (warning), each with
# long paths off and on; their names (a..., b...) need a work folder of at most LongFolderLimit - 2 characters
$ShortWorkLimit = $LongFolderLimit - 2
if (Start-Case 'folder path at the limit warns only above it') {
    if ($Work.Length -gt $ShortWorkLimit) {
        Write-Skip ("the work folder has $($Work.Length) characters, a test of the limit needs at most " +
                    "$ShortWorkLimit")
    } else {
        $results = @()
        foreach ($folder in @(@{ Name = 'a'; Length = $LongFolderLimit; Warns = $false },
                              @{ Name = 'b'; Length = $LongFolderLimit + 1; Warns = $true })) {
            $Dir = Join-Path $Work ($folder.Name * ($folder.Length - $Work.Length - 1))
            Add-CaseDir $Dir
            $null = New-Item -ItemType Directory -Force -Path $Dir
            Copy-Item -LiteralPath $Setup, $Starter -Destination $Dir
            foreach ($value in @('0', '1')) {
                Invoke-Setup @('--yes', '--dry-run', '--stop-after', '0') @{ SB_SETUP_FAKE_LONG_PATHS = $value }
                $results += ($Rc -eq 0 -and $Dir.Length -eq $folder.Length -and
                             (Test-Output "[0] folder path: $($folder.Length) characters") -and
                             (Test-Output $LongFolderWarning) -eq $folder.Warns)
            }
        }
        if ($results -notcontains $false) {
            Write-Pass
        } else {
            Write-Fail "results $($results -join ' ')"
        }
    }
}

if (Start-Case 'system packages not needed') {
    Invoke-Setup @('--yes', '--dry-run', '--stop-after', '2')
    Assert-Expect 0 '[2] system packages: not needed on Windows'
}

# Dry run
if (Start-Case 'dry run writes only the log') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--dry-run') + $custom)
    if ($Rc -eq 0 -and (Get-FilesInDir) -eq 'setup.log' -and (Test-Output 'dry run finished')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, files: $(Get-FilesInDir)"
    }
}

# Repositories, state and resume
if (Start-Case 'clone until step 3') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    $lib = Get-LibDir
    $apps = Join-Path $Dir 'repos\software-arm-incubation'
    $state = Join-Path $Dir 'setup-state.txt'
    if ($Rc -eq 0 -and (Test-Path -LiteralPath "$lib\script\tool-pins.txt") -and
        (& git -C $lib symbolic-ref --short HEAD) -eq 'work' -and
        -not (Test-Path -LiteralPath (Join-Path $apps 'software-arm-lib')) -and
        @(& git -C $apps config --get-regexp '^submodule\.').Count -eq 0 -and
        (& git -C $lib config core.longpaths) -eq 'true' -and
        ([System.IO.File]::ReadAllText($state) -match '(?m)^hash\.lib=[0-9a-f]{40}\r?$') -and
        (Test-FileLine $state 'done=3') -and (Test-Output '[3] git: git version') -and
        (Test-Log '[3] lib  ')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc or clone/state wrong"
    }
}

if (Start-Case 'resume skips done steps') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    $extra = $ZipEnv.Clone()
    $extra.SB_SETUP_FAKE_CMAKE_VERSION = '3.28.3'
    Invoke-Setup @('--yes', '--stop-after', '4') $extra
    if ($Rc -eq 0 -and (Test-Output 'continuing an earlier run, done steps: 0 1 2 3') -and
        (Test-Output '[3] done in an earlier run') -and (Test-Output '[4] CMake 3.28.3 from PATH') -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=4')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'resume rejects other options') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Invoke-Setup @('--yes', '--stop-after', '4', '--profile', 'custom', '--lib-url', $FixLib, '--lib-branch', 'other',
                   '--apps-url', $FixApps, '--apps-branch', 'work')
    Assert-Expect 2 "the earlier run used 'work'. Use --restart"
}

# Earlier layout: the library in the submodule path of the apps and none next to them. The setup stops before any step
# with the way to move it and changes nothing (also not with --restart).
if (Start-Case 'old layout stops with a hint') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    $old = Join-Path $Dir 'repos\software-arm-incubation\software-arm-lib'
    $lib = Get-LibDir
    # Without a clone next to the apps (a broken setup) the checks below fail, the tests go on
    if (Test-Path -LiteralPath $lib) {
        Move-Item -LiteralPath $lib -Destination $old
    }
    $state = Join-Path $Dir 'setup-state.txt'
    $stateBefore = [System.IO.File]::ReadAllText($state)
    Invoke-Setup @('--yes', '--stop-after', '4', '--restart')
    if ($Rc -eq 4 -and (Test-Path -LiteralPath (Join-Path $old '.git')) -and -not (Test-Path -LiteralPath $lib) -and
        (Test-Output "ERROR: the library is in $old, the submodule path of the earlier layout.") -and
        (Test-Output "Move it (Move-Item '$old' '$lib') and run the setup again") -and
        (Test-Path -LiteralPath $state) -and [System.IO.File]::ReadAllText($state) -ceq $stateBefore -and
        -not (Test-Path -LiteralPath "$state.old") -and
        -not (Test-Output '[0] ')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Both layouts: the clone next to the apps is used, the old one only gets a warning and stays
if (Start-Case 'old layout clone besides the new one warns') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    $old = Join-Path $Dir 'repos\software-arm-incubation\software-arm-lib'
    & git @Git clone -q -- $FixLib $old
    $extra = $ZipEnv.Clone()
    $extra.SB_SETUP_FAKE_CMAKE_VERSION = '3.28.3'
    Invoke-Setup @('--yes', '--stop-after', '4') $extra
    if ($Rc -eq 0 -and (Test-Path -LiteralPath (Join-Path $old '.git')) -and
        (Test-Output "WARNING: $old is a library clone of the earlier layout and is not used; the library is") -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=4')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'resume takes the old profile name eigen as custom') {
    $null = Get-CustomArgs
    New-TextFile (Join-Path $Dir 'setup-state.txt') ("option.profile=eigen`noption.lib_url=$FixLib`n" +
                                                     "option.lib_branch=work`noption.apps_url=$FixApps`n" +
                                                     "option.apps_branch=work`ndone=0`ndone=1`n")
    Invoke-Setup @('--yes', '--stop-after', '2')
    if ($Rc -eq 0 -and (Test-Output 'the earlier run used the profile eigen, now called custom') -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'option.profile=custom') -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=2')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'restart keeps repos') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Invoke-Setup (@('--yes', '--restart', '--stop-after', '3') + $custom)
    if ($Rc -eq 0 -and (Test-Path -LiteralPath (Join-Path $Dir 'setup-state.txt.old')) -and
        (Test-Output '[3] lib: existing clone kept') -and (Test-Output '[3] apps: existing clone kept')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'existing clone with wrong remote') {
    $custom = Get-CustomArgs
    $apps = Join-Path $Dir 'repos\software-arm-incubation'
    & git clone -q -- $FixLib $apps
    $before = & git -C $apps rev-parse HEAD
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    if ($Rc -eq 4 -and (Test-Output 'Nothing changed') -and (& git -C $apps rev-parse HEAD) -eq $before -and
        "$(& git -C $apps status --porcelain)" -eq '') {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'not empty folder is kept') {
    $custom = Get-CustomArgs
    New-TextFile (Join-Path $Dir 'repos\software-arm-incubation\file.txt') "mine`n"
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Assert-Expect 4 'exists and is not empty'
}

if (Start-Case 'dry run on existing clone') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Invoke-Setup (@('--yes', '--dry-run', '--restart') + $custom)
    Assert-Expect 0 '[3] lib: existing clone kept'
}

if (Start-Case 'resume without an earlier run') {
    Invoke-Setup @('--yes', '--dry-run', '--resume')
    Assert-Expect 2 '--resume: there is no earlier run'
}

if (Start-Case 'resume and restart') {
    Invoke-Setup @('--yes', '--dry-run', '--resume', '--restart')
    Assert-Expect 2 'choose one'
}

# git: from PATH, otherwise MinGit with its SHA-256
if (Start-Case 'mingit planned without git in PATH') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--dry-run') + $custom) @{ SB_SETUP_FAKE_GIT_IN_PATH = 'none' }
    if ($Rc -eq 0 -and (Test-Output '[0] git: none in PATH, step 3 takes MinGit') -and
        (Test-Output '[3] plan: download file:///nonexistent-sb-setup-test/MinGit-2.56.1.2-64-bit.zip') -and
        (Get-FilesInDir) -eq 'setup.log') {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, files: $(Get-FilesInDir)"
    }
}

if (Start-Case 'mingit wrong hash stops before extracting') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom) @{
        SB_SETUP_FAKE_GIT_IN_PATH = 'none'; SB_SETUP_FAKE_GIT_BASE_URL = $FixZipsUrl
    }
    $file = 'MinGit-2.56.1.2-64-bit.zip'
    if ($Rc -eq 2 -and (Test-Output "SHA-256 of $file is $(Get-Sha256 "$FixZips\$file")") -and
        (Test-Output 'Nothing extracted.') -and -not (Test-Path -LiteralPath (Join-Path $Dir "downloads\$file")) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir "downloads\$file.part")) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'mingit download failure stops') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom) @{ SB_SETUP_FAKE_GIT_IN_PATH = 'none' }
    if ($Rc -eq 2 -and (Test-Output ('download of file:///nonexistent-sb-setup-test/MinGit-2.56.1.2-64-bit.zip ' +
                                     'failed (the connection may be too slow or broken)')) -and
        (Test-Log '--speed-limit 10240 --speed-time 60 --connect-timeout 30 --retry 2')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# A server on 127.0.0.1 takes the connection and never answers (the TLS handshake hangs): curl gives up after the
# time of SB_SETUP_FAKE_DOWNLOAD_TIMEOUT and tries twice more. The download must stop with exit 2 within HangLimit
# seconds and remove the .part file an earlier run left there.
$HangTimeout = 2
$HangAttempts = 3
$HangLimit = 60
function Start-HangingServer {
    $listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, 0)
    $listener.Start()
    return $listener
}

function Test-HangingDownload([string]$Url, [string]$Part, [System.Diagnostics.Stopwatch]$Watch) {
    $seconds = $Watch.Elapsed.TotalSeconds
    return ($Rc -eq 2 -and (Test-Output "download of $Url failed (the connection may be too slow or broken)") -and
            $seconds -ge $HangTimeout * $HangAttempts -and $seconds -lt $HangLimit -and
            -not (Test-Path -LiteralPath $Part))
}

if (Start-Case 'mingit download that hangs stops') {
    $custom = Get-CustomArgs
    $server = Start-HangingServer
    $base = "https://127.0.0.1:$($server.LocalEndpoint.Port)"
    $file = 'MinGit-2.56.1.2-64-bit.zip'
    $part = Join-Path $Dir "downloads\$file.part"
    New-TextFile $part 'left by an earlier run'
    $watch = [System.Diagnostics.Stopwatch]::StartNew()
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom) @{
        SB_SETUP_FAKE_GIT_IN_PATH = 'none'; SB_SETUP_FAKE_GIT_BASE_URL = $base
        SB_SETUP_FAKE_DOWNLOAD_TIMEOUT = [string]$HangTimeout
    }
    $watch.Stop()
    $server.Stop()
    if ((Test-HangingDownload "$base/$file" $part $watch) -and
        (Test-Log "--speed-limit 10240 --speed-time $HangTimeout --connect-timeout $HangTimeout --retry 2")) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc after $([int]$watch.Elapsed.TotalSeconds) s"
    }
}

# A MinGit ZIP in Work\<name> with the file <inner> (a text file, not a working git) and its SHA-256 in the MinGit
# pin of the copy of the setup script in Dir; returns the URL of the folder
function New-MinGitFixture([string]$Name, [string]$Inner) {
    $src = Join-Path $Work "$Name src"
    $zips = Join-Path $Work $Name
    $Created.AddRange([string[]]@($src, $zips))
    if (-not (Test-Path -LiteralPath $zips)) {
        New-TextFile (Join-Path $src $Inner) 'test git'
        $null = New-Item -ItemType Directory -Force -Path $zips
        New-Zip $src "$zips\MinGit-2.56.1.2-64-bit.zip"
    }
    $file = Join-Path $script:Dir 'selfbus-setup.ps1'
    $text = [System.IO.File]::ReadAllText($file) -replace "(?m)^(\s+SHA256\s+= ')$($SbGitPinSha256)'",
                                                          "`${1}$(Get-Sha256 "$zips\MinGit-2.56.1.2-64-bit.zip")'"
    [System.IO.File]::WriteAllText($file, $text)
    return Get-FileUrl $zips
}
$SbGitPinSha256 = 'e9a9cad9be796c049d2bf709aadb728d85615011675b8e0c67548bda66f30d28'

if (Start-Case 'mingit extracted with tar') {
    $custom = Get-CustomArgs
    $url = New-MinGitFixture 'fixture mingit' 'cmd\git.exe'
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom) @{
        SB_SETUP_FAKE_GIT_IN_PATH = 'none'; SB_SETUP_FAKE_GIT_BASE_URL = $url
    }
    $git = Join-Path $Dir 'tools\git-2.56.1.windows.2\cmd\git.exe'
    if ((Test-Output "git: MinGit 2.56.1.windows.2 extracted to $Dir\tools\git-2.56.1.windows.2") -and
        (Test-Log "> $env:SystemRoot\System32\tar.exe -xf") -and
        [System.IO.File]::Exists($git) -and [System.IO.File]::ReadAllText($git) -eq 'test git' -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\.git-2.56.1.windows.2.part'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'mingit without cmd\git.exe stops') {
    $custom = Get-CustomArgs
    $url = New-MinGitFixture 'fixture mingit without git' 'bin\git.exe'
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom) @{
        SB_SETUP_FAKE_GIT_IN_PATH = 'none'; SB_SETUP_FAKE_GIT_BASE_URL = $url
    }
    if ($Rc -eq 2 -and (Test-Output 'extracting MinGit-2.56.1.2-64-bit.zip failed or it contains no cmd\git.exe') -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\git-2.56.1.windows.2'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'mingit replaces a folder without cmd\git.exe') {
    $custom = Get-CustomArgs
    $url = New-MinGitFixture 'fixture mingit' 'cmd\git.exe'
    New-TextFile (Join-Path $Dir 'tools\git-2.56.1.windows.2\left.txt') 'left from an earlier run'
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom) @{
        SB_SETUP_FAKE_GIT_IN_PATH = 'none'; SB_SETUP_FAKE_GIT_BASE_URL = $url
    }
    $git = Join-Path $Dir 'tools\git-2.56.1.windows.2\cmd\git.exe'
    if ((Test-Output 'git: MinGit 2.56.1.windows.2 extracted to') -and [System.IO.File]::Exists($git) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\git-2.56.1.windows.2\left.txt')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\git-2.56.1.windows.2\.git-2.56.1.windows.2.part'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Tools of step 4 (file://) and pins
if (Start-Case 'tools download with hash') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    $state = Join-Path $Dir 'setup-state.txt'
    if ($Rc -eq 0 -and (Test-Path -LiteralPath (Join-Path $Dir 'tools\cmake-9.9.9\bin\cmake.exe')) -and
        (Test-Path -LiteralPath (Join-Path $Dir 'tools\arm-gnu-toolchain-14.2.rel1\bin\arm-none-eabi-gcc.exe')) -and
        (Test-Path -LiteralPath (Join-Path $Dir 'tools\ninja-1.12.1\ninja.exe')) -and
        (Test-Path -LiteralPath (Join-Path $Dir 'downloads\cmake-9.9.9-windows-x86_64.zip')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\.extract')) -and
        (Test-FileLine $state "tool.cmake=$Dir\tools\cmake-9.9.9\bin\cmake.exe") -and
        (Test-FileLine $state "tool.arm=$Dir\tools\arm-gnu-toolchain-14.2.rel1")) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'tools again are not downloaded') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Invoke-Setup (@('--yes', '--restart', '--stop-after', '4') + $custom) $ZipEnv
    if ($Rc -eq 0 -and (Test-Output '[4] CMake 9.9.9 already in') -and
        (Test-Output '[4] Arm GNU Toolchain 14.2.rel1 already in') -and (Test-Output '[4] Ninja 1.12.1 already in') -and
        -not (Test-Output 'downloading')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'cmake download wrong hash') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Set-LibPin 'CMAKE_WINDOWS_X86_64_SHA256' $Zeros
    Invoke-Setup @('--yes', '--stop-after', '4') $ZipEnv
    if ($Rc -eq 2 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\cmake-9.9.9')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\cmake-9.9.9-windows-x86_64.zip')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\cmake-9.9.9-windows-x86_64.zip.part')) -and
        (Test-Output 'Nothing extracted')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'arm gnu download wrong hash') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Set-LibPin 'ARM_GNU_WINDOWS_X86_64_SHA256' $Zeros
    Invoke-Setup @('--yes', '--stop-after', '4') $ZipEnv
    if ($Rc -eq 2 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\arm-gnu-toolchain-14.2.rel1')) -and
        (Test-Output 'SHA-256 of arm-test-14.2.rel1.zip is') -and (Test-Output 'Nothing extracted')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# A file in downloads\ whose hash does not match the pin is not used: it is downloaded again
if (Start-Case 'changed file in downloads is downloaded again') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    New-TextFile (Join-Path $Dir 'downloads\cmake-9.9.9-windows-x86_64.zip') "changed`n"
    Invoke-Setup @('--yes', '--stop-after', '4') $ZipEnv
    if ($Rc -eq 0 -and (Test-Path -LiteralPath (Join-Path $Dir 'tools\cmake-9.9.9\bin\cmake.exe')) -and
        (Get-Sha256 (Join-Path $Dir 'downloads\cmake-9.9.9-windows-x86_64.zip')) -eq
        (Get-Sha256 "$FixZips\cmake-9.9.9-windows-x86_64.zip") -and
        (Test-Output "downloading $FixZipsUrl/cmake-9.9.9-windows-x86_64.zip") -and
        -not (Test-Output 'cmake-9.9.9-windows-x86_64.zip already downloaded')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# An archive with the pinned hash but without bin\cmake.exe in its top folder is not taken
if (Start-Case 'cmake archive without bin/cmake.exe') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    $bad = Join-Path $Work 'bad cmake'
    $Created.Add($bad)
    if (-not (Test-Path -LiteralPath $bad)) {
        New-TextFile "$bad\src\cmake-9.9.9-windows-x86_64\bin\ctest.exe" 'ctest'
        $null = New-Item -ItemType Directory -Force -Path "$bad\zip"
        New-Zip "$bad\src" "$bad\zip\cmake-9.9.9-windows-x86_64.zip"
    }
    Set-LibPin 'CMAKE_WINDOWS_X86_64_SHA256' (Get-Sha256 "$bad\zip\cmake-9.9.9-windows-x86_64.zip")
    $extra = $ZipEnv.Clone()
    $extra.SB_SETUP_FAKE_CMAKE_BASE_URL = Get-FileUrl "$bad\zip"
    Invoke-Setup @('--yes', '--stop-after', '4') $extra
    if ($Rc -eq 2 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\cmake-9.9.9')) -and
        (Test-Output 'cmake-9.9.9-windows-x86_64.zip does not contain exactly one bin\cmake.exe')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'library without the windows cmake pin') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    $file = Join-Path (Get-LibDir) 'script\tool-pins.txt'
    $lines = [System.IO.File]::ReadAllLines($file) | Where-Object { -not $_.StartsWith('CMAKE_WINDOWS') }
    [System.IO.File]::WriteAllText($file, (($lines -join "`n") + "`n"))
    Invoke-Setup @('--yes', '--stop-after', '4') $ZipEnv
    Assert-Expect 2 'has no Windows CMake pin; install CMake 3.28 or newer'
}

if (Start-Case 'no download and missing tools') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '4', '--no-download') + $custom) $ZipEnv
    Assert-Expect 2 'is not in'
}

$PinCases = @(
    , @('pins with a square bracket', 'CMAKE_BASE_URL', 'https://example.invalid/[9.9.9]', 'unsupported character')
    , @('pins cmake url not https', 'CMAKE_BASE_URL', 'http://example.invalid/v9.9.9',
        'CMAKE_BASE_URL must start with https://')
    , @('pins cmake hash not hex', 'CMAKE_WINDOWS_X86_64_SHA256', ('A' * 64),
        'CMAKE_WINDOWS_X86_64_SHA256 is not a SHA-256')
    , @('pins cmake without the version', 'CMAKE_VERSION', '9.9.8',
        'neither CMAKE_BASE_URL nor CMAKE_WINDOWS_X86_64_FILE contains 9.9.8')
)
foreach ($pinCase in $PinCases) {
    if (Start-Case $pinCase[0]) {
        $custom = Get-CustomArgs
        Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
        Set-LibPin $pinCase[1] $pinCase[2]
        Invoke-Setup @('--yes', '--stop-after', '4') $ZipEnv
        Assert-Expect 2 $pinCase[3]
    }
}

if (Start-Case 'pins duplicate key') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Add-Content -LiteralPath (Join-Path (Get-LibDir) 'script\tool-pins.txt') -Value 'CMAKE_VERSION=9.9.9'
    Invoke-Setup @('--yes', '--stop-after', '4') $ZipEnv
    Assert-Expect 2 'duplicate key CMAKE_VERSION'
}

# Pico SDK (Git, commit pin) and picotool (release ZIP) of step 4
if (Start-Case 'pico sdk and picotool set up') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    $state = Join-Path $Dir 'setup-state.txt'
    $sdk = Join-Path $Dir 'tools\pico-sdk-2.2.0'
    $head = ''
    if (Test-Path -LiteralPath "$sdk\.git") {
        $head = & git -C $sdk rev-parse HEAD
    }
    if ($Rc -eq 0 -and $head -eq (& git -C $FixSdk rev-parse HEAD) -and
        (Test-Output "[4] Pico SDK 2.2.0 in $sdk, commit $head checked") -and
        (Test-Path -LiteralPath (Join-Path $Dir 'tools\picotool-2.2.0\picotool\picotoolConfig.cmake')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\.pico-sdk-2.2.0.part')) -and
        (Test-FileLine $state "tool.pico_sdk=$sdk") -and (Test-FileLine $state "hash.pico_sdk=$head") -and
        (Test-FileLine $state "tool.picotool_dir=$Dir\tools\picotool-2.2.0\picotool") -and
        (Test-FileLine $state "hash.picotool=$(Get-Sha256 "$FixZips\picotool-2.2.0-x64-win.zip")")) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, head $head"
    }
}

if (Start-Case 'pico sdk and picotool again are kept') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Invoke-Setup (@('--yes', '--restart', '--stop-after', '4') + $custom) $ZipEnv
    if ($Rc -eq 0 -and (Test-Output '[4] Pico SDK 2.2.0 already in') -and
        (Test-Output '[4] picotool 2.2.0 already in') -and -not (Test-Output 'cloning') -and
        -not (Test-Output 'downloading')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'pico sdk at another commit than the pin') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Set-LibPin 'PICO_SDK_COMMIT' ('1' * 40)
    Invoke-Setup @('--yes', '--stop-after', '4') $ZipEnv
    if ($Rc -eq 2 -and (Test-Output "expected $('1' * 40). Nothing kept.") -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\pico-sdk-2.2.0')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\.pico-sdk-2.2.0.part'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'pico sdk folder that is no clone') {
    $custom = Get-CustomArgs
    New-TextFile (Join-Path $Dir 'tools\pico-sdk-2.2.0\mine.txt') 'mine'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    if ($Rc -eq 2 -and (Test-Output 'exists and is no Git clone, nothing changed') -and
        (Test-Path -LiteralPath (Join-Path $Dir 'tools\pico-sdk-2.2.0\mine.txt'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'pico sdk clone fails') {
    $custom = Get-CustomArgs
    $extra = $ZipEnv.Clone()
    $extra.SB_SETUP_FAKE_PICO_SDK_GIT_URL = $BaseEnv.SB_SETUP_FAKE_PICO_SDK_GIT_URL
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $extra
    if ($Rc -eq 2 -and (Test-Output 'Pico SDK: git clone of C:\nonexistent-sb-setup-test\pico-sdk (2.2.0) failed') -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\.pico-sdk-2.2.0.part'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'picotool wrong hash stops before extracting') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Set-LibPin 'PICOTOOL_WINDOWS_X86_64_SHA256' $Zeros
    Invoke-Setup @('--yes', '--stop-after', '4') $ZipEnv
    if ($Rc -eq 2 -and (Test-Output 'SHA-256 of picotool-2.2.0-x64-win.zip is') -and
        (Test-Output 'Nothing extracted') -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\picotool-2.2.0')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\picotool-2.2.0-x64-win.zip'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'picotool without picotoolConfig.cmake') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    $bad = Join-Path $Work 'bad picotool'
    $Created.Add($bad)
    if (-not (Test-Path -LiteralPath $bad)) {
        New-TextFile "$bad\src\picotool\picotool.exe" 'picotool'
        $null = New-Item -ItemType Directory -Force -Path "$bad\zip"
        New-Zip "$bad\src" "$bad\zip\picotool-2.2.0-x64-win.zip"
    }
    Set-LibPin 'PICOTOOL_WINDOWS_X86_64_SHA256' (Get-Sha256 "$bad\zip\picotool-2.2.0-x64-win.zip")
    $extra = $ZipEnv.Clone()
    $extra.SB_SETUP_FAKE_PICOTOOL_BASE_URL = Get-FileUrl "$bad\zip"
    Invoke-Setup @('--yes', '--stop-after', '4') $extra
    if ($Rc -eq 2 -and (Test-Output 'picotool: no picotoolConfig.cmake in') -and
        -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=4')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'no-rp skips pico sdk and picotool') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '4', '--no-rp') + $custom) $ZipEnv
    if ($Rc -eq 0 -and (Test-Output '[4] Pico SDK and picotool: skipped (--no-rp)') -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\pico-sdk-2.2.0')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\picotool-2.2.0'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'pico sdk and picotool planned in a dry run') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Invoke-Setup (@('--yes', '--dry-run', '--restart') + $custom) $ZipEnv
    if ($Rc -eq 0 -and (Test-Output "[4] plan: git clone --depth 1 --branch 2.2.0 $FixSdk") -and
        (Test-Output "[4] plan: download $FixZipsUrl/picotool-2.2.0-x64-win.zip") -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

$PinCases = @(
    , @('pins pico sdk commit not hex', 'PICO_SDK_COMMIT', 'abc', 'PICO_SDK_COMMIT is not a commit')
    , @('pins pico sdk url not https', 'PICO_SDK_GIT_URL', 'http://example.invalid/pico-sdk.git',
        'PICO_SDK_GIT_URL must start with https://')
    , @('pins picotool hash not hex', 'PICOTOOL_WINDOWS_X86_64_SHA256', ('A' * 64),
        'PICOTOOL_WINDOWS_X86_64_SHA256 is not a SHA-256')
)
foreach ($pinCase in $PinCases) {
    if (Start-Case $pinCase[0]) {
        $custom = Get-CustomArgs
        Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
        Set-LibPin $pinCase[1] $pinCase[2]
        Invoke-Setup @('--yes', '--stop-after', '4') $ZipEnv
        Assert-Expect 2 $pinCase[3]
    }
}

# Debug tools of step 6: OpenOCD (ZIP), USB access (only read, device list of the hook), GDB (stub)
if (Start-Case 'openocd usb and gdb in step 6') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) $ZipEnv
    $state = Join-Path $Dir 'setup-state.txt'
    if ($Rc -eq 0 -and (Test-Path -LiteralPath (Join-Path $Dir 'tools\openocd-0.12.0-7\bin\openocd.exe')) -and
        (Test-Output "[6] OpenOCD 0.12.0-7 extracted to $Dir\tools\openocd-0.12.0-7") -and
        (Test-FileLine $state "tool.openocd=$Dir\tools\openocd-0.12.0-7") -and
        (Test-FileLine $state "hash.openocd=$(Get-Sha256 "$FixZips\xpack-openocd-0.12.0-7-win32-x64.zip")") -and
        (Test-Output ('[6] USB: no probe plugged in (SBDAP 1209:da42, Raspberry Pi Debug Probe 2e8a:000c); not ' +
                      'needed for the setup')) -and
        (Test-FileLine $state 'usb=no probe plugged in (SBDAP 1209:da42, Raspberry Pi Debug Probe 2e8a:000c)') -and
        (Test-Output '[6] GDB: GNU gdb test 15.2') -and (Test-FileLine $state 'done=6')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'openocd wrong hash stops before extracting') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Set-LibPin 'OPENOCD_WINDOWS_X86_64_SHA256' $Zeros
    Invoke-Setup @('--yes', '--stop-after', '6') $ZipEnv
    if ($Rc -eq 2 -and (Test-Output 'SHA-256 of xpack-openocd-0.12.0-7-win32-x64.zip is') -and
        (Test-Output 'Nothing extracted') -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\openocd-0.12.0-7')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\xpack-openocd-0.12.0-7-win32-x64.zip'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'pins openocd hash not hex') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    Set-LibPin 'OPENOCD_WINDOWS_X86_64_SHA256' ('A' * 64)
    Invoke-Setup @('--yes', '--stop-after', '6') $ZipEnv
    Assert-Expect 2 'OPENOCD_WINDOWS_X86_64_SHA256 is not a SHA-256'
}

# A list of USB devices for the hook SB_SETUP_FAKE_USB_DEVICES in Dir; returns the hooks of a run up to step 6
function Get-UsbEnv([string[]]$Lines) {
    $file = "$script:Dir.usb.txt"
    [System.IO.File]::WriteAllLines($file, $Lines)
    $extra = $ZipEnv.Clone()
    $extra.SB_SETUP_FAKE_USB_DEVICES = $file
    return $extra
}

if (Start-Case 'usb probe with winusb') {
    $custom = Get-CustomArgs
    # The composite device has usbccgp, its CMSIS-DAP v2 interface WinUSB; the other IDs are no probe of the setup
    $extra = Get-UsbEnv @('USB\VID_1209&PID_DA42\E6614103E7 usbccgp',
                          'USB\VID_1209&PID_DA42&MI_00\7&1A2B&0&0000 WinUSB',
                          'USB\VID_1209&PID_DA42&MI_01\7&1A2B&0&0001 usbser', 'USB\VID_2E8A&PID_000F\BOOT WinUSB',
                          'USB\VID_2E8A&PID_000CX\OTHER WinUSB')
    Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) $extra
    if ($Rc -eq 0 -and (Test-Output '[6] USB: SBDAP (1209:da42) found with WinUSB') -and
        -not (Test-Output 'Raspberry Pi Debug Probe (2e8a:000c) found') -and -not (Test-Output '[6] WARNING') -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'usb=SBDAP (1209:da42) with WinUSB')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Three SBDAPs as in the project VM: CMSIS-DAP v1 over HID, a serial port and a DFU interface without driver each
if (Start-Case 'usb probes with hid are taken without a warning') {
    $custom = Get-CustomArgs
    $lines = @()
    foreach ($n in @('A', 'B', 'C')) {
        $lines += @("USB\VID_1209&PID_DA42\SERIAL$n usbccgp", "USB\VID_1209&PID_DA42&MI_00\6&$n&0&0000 HidUsb",
                    "USB\VID_1209&PID_DA42&MI_01\6&$n&0&0001 usbser", "USB\VID_1209&PID_DA42&MI_03\6&$n&0&0003")
    }
    Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) (Get-UsbEnv $lines)
    if ($Rc -eq 0 -and
        (Test-Output ('[6] USB: SBDAP (1209:da42), 3 devices found with HID (CMSIS-DAP v1), OpenOCD takes it ' +
                      'without a driver')) -and -not (Test-Output '[6] WARNING') -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'usb=SBDAP (1209:da42), 3 devices with HID (CMSIS-DAP v1)')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'usb probe without winusb only warns') {
    $custom = Get-CustomArgs
    $extra = Get-UsbEnv @('USB\VID_2E8A&PID_000C\E66 usbccgp', 'USB\VID_2E8A&PID_000C&MI_00\8&2 libusbK',
                          'USB\VID_2E8A&PID_000C&MI_01\8&3 usbser')
    Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) $extra
    if ($Rc -eq 0 -and
        (Test-Output ('[6] WARNING: USB: Raspberry Pi Debug Probe (2e8a:000c) found without WinUSB and HID (driver: ' +
                      'libusbK, usbccgp, usbser); OpenOCD needs WinUSB for CMSIS-DAP v2 or HID for v1, see the ' +
                      'README (Windows, Zadig)')) -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=6')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'usb device list not readable only warns') {
    $custom = Get-CustomArgs
    $extra = $ZipEnv.Clone()
    $extra.SB_SETUP_FAKE_USB_DEVICES = Join-Path $Dir 'missing usb list.txt'
    Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) $extra
    if ($Rc -eq 0 -and (Test-Output '[6] WARNING: USB: the device list of Windows could not be read') -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=6')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'no-debug skips the debug tools') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--no-debug') + $custom) $BuildEnv
    $report = Join-Path $Dir 'setup-report.txt'
    if ($Rc -eq 0 -and (Test-Output '[6] debug tools: skipped (--no-debug)') -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\openocd-0.12.0-7')) -and
        (Test-FileLine $report '  7f  SKIP (--no-debug)') -and (Test-FileLine $report '  7g  SKIP (--no-debug)') -and
        (Test-FileLine $report '  7h  SKIP (--no-debug)') -and
        (Test-FileLine $report '  OpenOCD, USB, GDB: not set up (--no-debug)')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'gdb that does not start only warns') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes') + $custom) ($BuildEnv + @{ SB_TEST_GDB_RC = '1' })
    $report = Join-Path $Dir 'setup-report.txt'
    if ($Rc -eq 0 -and (Test-Output 'arm-none-eabi-gdb.exe --version failed: gdb: missing python313.dll') -and
        (Test-FileLine $report '  7g  WARN (does not start (gdb: missing python313.dll))') -and
        (Test-FileLine $report '  7f  PASS')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'openocd that does not start fails 7f') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes') + $custom) ($BuildEnv + @{ SB_TEST_OPENOCD_RC = '1' })
    $report = Join-Path $Dir 'setup-report.txt'
    if ($Rc -eq 5 -and (Test-Output 'openocd.exe --version failed: Error: no device found') -and
        (Test-FileLine $report '  7f  FAIL') -and (Test-FileLine $report '  7   FAIL')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'openocd without a target configuration fails 7f') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '3') + $custom)
    $bad = Join-Path $Work 'bad openocd'
    $Created.Add($bad)
    if (-not (Test-Path -LiteralPath $bad)) {
        New-TextFile "$bad\src\xpack-openocd-0.12.0-7\bin\openocd.exe" 'openocd'
        New-TextFile "$bad\src\xpack-openocd-0.12.0-7\openocd\scripts\target\rp2350.cfg" "# test`n"
        $null = New-Item -ItemType Directory -Force -Path "$bad\zip"
        New-Zip "$bad\src" "$bad\zip\xpack-openocd-0.12.0-7-win32-x64.zip"
    }
    Set-LibPin 'OPENOCD_WINDOWS_X86_64_SHA256' (Get-Sha256 "$bad\zip\xpack-openocd-0.12.0-7-win32-x64.zip")
    $extra = $BuildEnv.Clone()
    $extra.SB_SETUP_FAKE_OPENOCD_BASE_URL = Get-FileUrl "$bad\zip"
    Invoke-Setup @('--yes') $extra
    $report = Join-Path $Dir 'setup-report.txt'
    if ($Rc -eq 5 -and (Test-Output '[7] (f) target/rp2350.cfg found') -and
        (Test-Output "(f) FAIL: $Dir\tools\openocd-0.12.0-7\openocd\scripts\target\lpc11xx.cfg missing") -and
        (Test-FileLine $report '  7f  FAIL')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Probe check (7h) with the stub openocd.cmd: no hardware. The calls of the stub are in the log of the case.
function Get-StubCalls {
    $file = "$script:Dir.cmake.log"
    if (-not (Test-Path -LiteralPath $file)) {
        return @()
    }
    return @([System.IO.File]::ReadAllLines($file) | Where-Object { $_.StartsWith('openocd -s ') })
}

if (Start-Case 'probe check of the rp2350 with a stub') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--probe-check') + $custom) $BuildEnv
    $calls = @(Get-StubCalls)
    if ($Rc -eq 0 -and (Test-FileLine (Join-Path $Dir 'setup-report.txt') '  7h  PASS (rp2350)') -and
        (Test-Output '[7] (h) probe check of the rp2350: openocd -f openocd/sbdap_pico2.cfg -c init -c targets') -and
        $calls.Count -eq 1 -and
        $calls[0].Contains('openocd\scripts" -f openocd/sbdap_pico2.cfg -c init -c targets -c shutdown') -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'probe.target=rp2350')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, calls: $($calls -join ' | ')"
    }
}

if (Start-Case 'probe check of the lpc1115 with a stub') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--probe-check', '--probe-target', 'lpc1115') + $custom) $BuildEnv
    $calls = @(Get-StubCalls)
    if ($Rc -eq 0 -and (Test-FileLine (Join-Path $Dir 'setup-report.txt') '  7h  PASS (lpc1115)') -and
        $calls.Count -eq 1 -and $calls[0].Contains('-f openocd/sbdap_lpc1115.cfg -c init -c targets -c shutdown') -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'probe.target=lpc1115')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, calls: $($calls -join ' | ')"
    }
}

# After a finished setup --probe-check runs only (h); without --probe-target it checks the target of the earlier check
if (Start-Case 'probe check after a finished setup takes the earlier target') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--probe-check', '--probe-target', 'lpc1115') + $custom) $BuildEnv
    Invoke-Setup @('--yes', '--probe-check') $BuildEnv
    $calls = @(Get-StubCalls)
    if ($Rc -eq 0 -and (Test-Output '[7] done in an earlier run') -and (Test-Output '[7] (h) PASS (lpc1115)') -and
        $calls.Count -eq 2 -and $calls[1].Contains('-f openocd/sbdap_lpc1115.cfg') -and
        -not ($calls -join ' ').Contains('sbdap_pico2.cfg')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, calls: $($calls -join ' | ')"
    }
}

if (Start-Case 'probe check without a probe fails') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes') + $custom) $BuildEnv
    Invoke-Setup @('--yes', '--probe-check') ($BuildEnv + @{ SB_TEST_PROBE_RC = '1' })
    if ($Rc -eq 5 -and (Test-Output '(h) FAIL (rp2350): OpenOCD found no probe or no target, see setup.log') -and
        (Test-Output 'probe check failed') -and (Test-Log 'Error: unable to find a matching CMSIS-DAP device')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'probe check fails in the build check') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--probe-check') + $custom) ($BuildEnv + @{ SB_TEST_PROBE_RC = '1' })
    $report = Join-Path $Dir 'setup-report.txt'
    if ($Rc -eq 5 -and (Test-FileLine $report '  7h  FAIL (rp2350)') -and (Test-FileLine $report '  7f  PASS') -and
        -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=7')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# RP2350 build check (7d) with the stub cmake.cmd: both examples of the library and out8-bcu1, with the Pico SDK and
# picotool of step 4
if (Start-Case 'rp2350 builds with stubs') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes') + $custom) $BuildEnv
    $calls = @()
    if (Test-Path -LiteralPath "$Dir.cmake.log") {
        $calls = [System.IO.File]::ReadAllLines("$Dir.cmake.log")
    }
    $rp = @($calls | Where-Object { $_ -ceq '--workflow --preset build-rp2350-pico2-all --fresh' })
    $sdk = "$Dir\tools\pico-sdk-2.2.0".Replace('\', '/')
    $picotool = "$Dir\tools\picotool-2.2.0\picotool".Replace('\', '/')
    $lib = Get-LibDir
    $rpEnv = @($calls | Where-Object { $_.StartsWith("rpenv PICO_SDK_PATH=$sdk PICOTOOL_DIR=$picotool in ") })
    if ($Rc -eq 0 -and $rp.Count -eq 3 -and (Test-FileLine (Join-Path $Dir 'setup-report.txt') '  7d  PASS') -and
        ($rpEnv -ccontains "rpenv PICO_SDK_PATH=$sdk PICOTOOL_DIR=$picotool in $lib\examples\rp2350-smoke") -and
        ($rpEnv -ccontains "rpenv PICO_SDK_PATH=$sdk PICOTOOL_DIR=$picotool in $lib\examples\rp2350-knx-bcu1") -and
        ($rpEnv -ccontains ("rpenv PICO_SDK_PATH=$sdk PICOTOOL_DIR=$picotool in $Dir\repos\software-arm-incubation\" +
                            'actuators\outputs\out8-bcu1')) -and
        (Test-Output '[7] (d) repos\software-arm-lib\examples\rp2350-smoke: cmake --workflow') -and
        (Test-Output '[7] (d) PASS')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, rp calls $($rp.Count), env $($rpEnv.Count)"
    }
}

if (Start-Case 'rp2350 build fails') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes') + $custom) ($BuildEnv + @{ SB_TEST_RP_RC = '1' })
    $report = Join-Path $Dir 'setup-report.txt'
    if ($Rc -eq 5 -and (Test-Output '(d) FAIL: RP2350 build in') -and (Test-FileLine $report '  7a  PASS') -and
        (Test-FileLine $report '  7b  PASS') -and (Test-FileLine $report '  7d  FAIL') -and
        -not (Test-Output '(d) PASS')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'rp2350 example without presets fails 7d') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) $BuildEnv
    $presets = Join-Path (Get-LibDir) 'examples\rp2350-knx-bcu1\CMakePresets.json'
    Move-Item -LiteralPath $presets -Destination (Join-Path $Dir 'presets.off')
    Invoke-Setup @('--yes') $BuildEnv
    if ($Rc -eq 5 -and (Test-Output "(d) FAIL: $(Split-Path -Parent $presets)\CMakePresets.json missing") -and
        (Test-FileLine (Join-Path $Dir 'setup-report.txt') '  7d  FAIL')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'no-rp skips the rp2350 build check') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--no-rp') + $custom) $BuildEnv
    $report = Join-Path $Dir 'setup-report.txt'
    $calls = ''
    if (Test-Path -LiteralPath "$Dir.cmake.log") {
        $calls = [System.IO.File]::ReadAllText("$Dir.cmake.log")
    }
    $envText = ''
    if (Test-Path -LiteralPath (Join-Path $Dir 'selfbus-env.ps1')) {
        $envText = [System.IO.File]::ReadAllText((Join-Path $Dir 'selfbus-env.ps1'))
    }
    if ($Rc -eq 0 -and (Test-FileLine $report '  7d  SKIP (--no-rp)') -and
        (Test-FileLine $report '  7e  SKIP (--no-rp)') -and
        (Test-FileLine $report '  Pico SDK, picotool: not set up (--no-rp)') -and
        -not $calls.Contains('build-rp2350-pico2-all') -and $envText.Contains('ARM_TOOLCHAIN_PATH') -and
        -not $envText.Contains('PICO_SDK_PATH') -and -not $envText.Contains('picotool')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'rp2350 host tests skip without a host compiler') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--with-host-tests') + $custom) $BuildEnv
    if ($Rc -eq 0 -and (Test-FileLine (Join-Path $Dir 'setup-report.txt') `
                            '  7e  SKIP (no host compiler g++, clang++ or cl in PATH)')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'dry run plans the rp2350 build check') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--dry-run', '--with-host-tests') + $custom)
    if ($Rc -eq 0 -and (Test-Output ('[7] plan: (d) cmake --workflow --preset build-rp2350-pico2-all in ' +
                                     'examples/rp2350-smoke, examples/rp2350-knx-bcu1 and out8-bcu1')) -and
        (Test-Output '[7] plan: (e) RP2350 host tests in test/rp2350-host')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# The starter and step 3 carry a copy of pins of tool-pins.txt: both must be equal
if (Start-Case 'copied pins equal tool-pins.txt') {
    $pins = @{}
    foreach ($line in [System.IO.File]::ReadAllLines($PinsFile)) {
        if ($line -match '^([A-Z0-9_]+)=(.*)$') {
            $pins[$Matches[1]] = $Matches[2]
        }
    }
    $starterText = [System.IO.File]::ReadAllText($Starter)
    $setupText = [System.IO.File]::ReadAllText($Setup)
    $missing = @()
    foreach ($key in @('VERSION', 'BASE_URL', 'WINDOWS_X86_64_FILE', 'WINDOWS_X86_64_SHA256')) {
        $name = $key.Replace('WINDOWS_X86_64_', '')
        if (-not $starterText.Contains("set `"SB_PWSH_$name=$($pins["PWSH_$key"])`"")) {
            $missing += "PWSH_$key"
        }
        if ($setupText -notmatch "(?m)^\s+$name\s+= '$([regex]::Escape($pins["MINGIT_$key"]))'\r?$") {
            $missing += "MINGIT_$key"
        }
    }
    if ($missing.Count -eq 0) {
        Write-Pass
    } else {
        Write-Fail "not equal: $($missing -join ' ')"
    }
}

# IDE: step 5
if (Start-Case 'ide none sets up no ide') {
    $custom = Get-CustomArgs 'none'
    Invoke-Setup (@('--yes', '--stop-after', '5') + $custom) $ZipEnv
    if ($Rc -eq 0 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'workspace')) -and
        @(Get-ChildItem -LiteralPath (Join-Path $Dir 'tools') -Filter 'vscode-*').Count -eq 0 -and
        @(Get-ChildItem -LiteralPath (Join-Path $Dir 'tools') -Filter 'clion-*').Count -eq 0 -and
        (Test-Output '[5] IDE: none (--ide none); use selfbus-env.ps1 or selfbus-env.cmd with CMake') -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'option.ide=none')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# The earlier run stopped before step 5, so it has no IDE yet: an IDE given now counts and goes to the state; a run
# after that with another IDE stops
if (Start-Case 'resume takes an ide given now and keeps it') {
    $custom = Get-CustomArgs ''
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    $empty = Test-FileLine (Join-Path $Dir 'setup-state.txt') 'option.ide='
    Invoke-Setup @('--yes', '--stop-after', '5', '--ide', 'none') $ZipEnv
    $first = $Rc
    $kept = Test-FileLine (Join-Path $Dir 'setup-state.txt') 'option.ide=none'
    Invoke-Setup @('--yes', '--ide', 'vscode') $ZipEnv
    if ($empty -and $first -eq 0 -and $kept -and $Rc -eq 2 -and
        (Test-Output "option ide is 'vscode', the earlier run used 'none'. Use --restart to start again.")) {
        Write-Pass
    } else {
        Write-Fail "rc $first and $Rc"
    }
}

# Step 0 counts VS Code when the IDE is asked in step 5; CLion needs more, so step 5 checks the space again
if (Start-Case 'clion chosen in step 5 checks the space again') {
    $custom = Get-CustomArgs ''
    $free = @{ SB_SETUP_FAKE_FREE_KB = [string](10 * 1024 * 1024) }
    Invoke-Setup (@('--stop-after', '5') + $custom) ($ZipEnv + $free) "clion`n"
    if ($Rc -eq 2 -and (Test-Output '[0] free space: 10 GB, 6 GB needed with VS Code') -and
        (Test-Output "[5] ERROR: only 10 GB free in $Dir, 14 GB are needed (about 9.5 GB with CLion)") -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=4') -and
        -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=5')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# The IDE that step 5 asked for goes to the state before its download: a run that stops there continues with it
if (Start-Case 'ide asked in step 5 stays in the state after a stop') {
    $custom = Get-CustomArgs ''
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Set-LibPin 'VSCODE_WINDOWS_X86_64_SHA256' $Zeros
    Invoke-Setup @('--stop-after', '5') $ZipEnv "`n"
    if ($Rc -eq 2 -and (Test-Log 'IDE (none vscode clion mcuxpresso) -> vscode') -and
        (Test-Output 'Nothing extracted') -and (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'option.ide=vscode')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# IDE: VS Code and its extensions from the fixtures
if (Start-Case 'vscode in a dry run') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Invoke-Setup @('--yes', '--dry-run') $ZipEnv
    $lines = @($Output -split "`r?`n")
    $dep = [array]::IndexOf($lines, ('[5] plan: code --install-extension test.dep-1.0.0.vsix (test.dep 1.0.0, ' +
                                     'SHA-256 checked)'))
    if ($Rc -eq 0 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\vscode-1.99.0')) -and
        (Test-Output "[5] plan: download $FixZipsUrl/VSCode-win32-x64-1.99.0.zip (SHA-256 ") -and
        (Test-Output "and extract it to $Dir\tools\vscode-1.99.0, portable mode (data\ in that folder)") -and
        $dep -ge 0 -and $lines[$dep + 1] -eq
            '[5] plan: code --install-extension test.main-2.0.0.vsix (test.main 2.0.0, SHA-256 checked)') {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'vscode with stubs') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '5') + $custom) $ZipEnv
    $code = Join-Path $Dir 'tools\vscode-1.99.0'
    $extensions = Join-Path $code 'data\extensions.txt'
    if ($Rc -eq 0 -and (Test-Path -LiteralPath (Join-Path $code 'bin\code.cmd')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\.extract')) -and (Test-Path -LiteralPath $extensions) -and
        ([System.IO.File]::ReadAllLines($extensions) -join ' ') -eq 'test.dep@1.0.0 test.main@2.0.0' -and
        (Test-Path -LiteralPath (Join-Path $code 'data\tmp') -PathType Container) -and
        (Test-Path -LiteralPath (Join-Path $code 'data\cpptools\browse') -PathType Container) -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') "tool.vscode=$code") -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'option.ide=vscode') -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\VSCode-win32-x64-1.99.0.zip')) -and
        (Test-Path -LiteralPath (Join-Path $Dir 'downloads\test.main-2.0.0.vsix')) -and
        (Test-Output "[5] VS Code 1.99.0 extracted to $code, downloads\VSCode-win32-x64-1.99.0.zip removed") -and
        (Test-Output '[5] extension test.main 2.0.0 installed')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
    $VscodeDir = $Dir
}

# settings.json of the portable VS Code: valid JSON with the values of the setup; the caches of the C/C++ extension in
# data\cpptools\
if (Start-Case 'vscode settings') {
    if (-not (Test-Path variable:VscodeDir)) {
        Write-Fail 'needs the test vscode with stubs'
    } else {
        $code = Join-Path $VscodeDir 'tools\vscode-1.99.0'
        $settings = $null
        try {
            $settings = [System.IO.File]::ReadAllText((Join-Path $code 'data\user-data\User\settings.json')) |
                        ConvertFrom-Json -AsHashtable
        } catch {
            $settings = $null
        }
        $expected = [ordered]@{
            'update.mode' = 'none'; 'extensions.autoUpdate' = 'off'; 'extensions.autoCheckUpdates' = $false
            'extensions.ignoreRecommendations' = $true; 'telemetry.telemetryLevel' = 'off'
            'cmake.enableAutomaticKitScan' = $false; 'C_Cpp.intelliSenseCachePath' = "$code\data\cpptools"
            'C_Cpp.default.browse.databaseFilename' = (
                "$code\data\cpptools\browse\`${workspaceFolderBasename}.browse.vc.db")
            'chat.disableAIFeatures' = $true
        }
        $wrong = @()
        foreach ($key in $expected.Keys) {
            if ($null -eq $settings -or -not $settings.ContainsKey($key) -or $settings[$key] -cne $expected[$key]) {
                $wrong += $key
            }
        }
        if ($null -ne $settings -and $wrong.Count -eq 0 -and $settings.Count -eq $expected.Count) {
            Write-Pass
        } else {
            Write-Fail "wrong or missing: $($wrong -join ' ')"
        }
    }
}

if (Start-Case 'vscode again keeps its extensions and settings.json') {
    if (-not (Test-Path variable:VscodeDir)) {
        Write-Fail 'needs the test vscode with stubs'
    } else {
        $Dir = $VscodeDir
        $settings = Join-Path $Dir 'tools\vscode-1.99.0\data\user-data\User\settings.json'
        $before = Get-Sha256 $settings
        Invoke-Setup (@('--yes', '--restart', '--stop-after', '5') + (Get-CustomArgs 'vscode')) $ZipEnv
        $extensions = Join-Path $Dir 'tools\vscode-1.99.0\data\extensions.txt'
        if ($Rc -eq 0 -and @([System.IO.File]::ReadAllLines($extensions)).Count -eq 2 -and
            (Test-Output '[5] VS Code 1.99.0 already in') -and
            (Test-Output '[5] extension test.dep 1.0.0 already installed') -and
            (Test-Output '[5] extension test.main 2.0.0 already installed') -and
            (Get-Sha256 $settings) -eq $before -and
            (Test-Output '[5] existing settings.json kept, it has all keys of the setup') -and
            (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'ide.settings_missing=')) {
            Write-Pass
        } else {
            Write-Fail "rc $Rc"
        }
    }
}

# An existing settings.json is the developer's: it stays, the keys of the setup that it lacks are named
if (Start-Case 'existing settings.json lacking keys is kept') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '5') + $custom) $ZipEnv
    $settings = Join-Path $Dir 'tools\vscode-1.99.0\data\user-data\User\settings.json'
    New-TextFile $settings "{`"update.mode`": `"none`"}`n"
    Invoke-Setup (@('--yes', '--restart', '--stop-after', '5') + (Get-CustomArgs 'vscode')) $ZipEnv
    if ($Rc -eq 0 -and [System.IO.File]::ReadAllText($settings) -eq "{`"update.mode`": `"none`"}`n" -and
        (Test-Output 'lacks extensions.autoUpdate, extensions.autoCheckUpdates,') -and
        (Test-Output 'delete it and run the setup again with --restart to get them') -and
        -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'ide.settings_missing=')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'vscode wrong hash stops before extracting') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Set-LibPin 'VSCODE_WINDOWS_X86_64_SHA256' $Zeros
    Invoke-Setup @('--yes', '--stop-after', '5') $ZipEnv
    if ($Rc -eq 2 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\vscode-1.99.0')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\.extract')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\VSCode-win32-x64-1.99.0.zip')) -and
        (Test-Output 'Nothing extracted') -and -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=5')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'vsix wrong hash stops before the install') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Set-LibPin 'VSCODE_EXT_MAIN_WINDOWS_X86_64_SHA256' $Zeros
    Invoke-Setup @('--yes', '--stop-after', '5') $ZipEnv
    $extensions = Join-Path $Dir 'tools\vscode-1.99.0\data\extensions.txt'
    if ($Rc -eq 2 -and (Test-Path -LiteralPath $extensions) -and
        ([System.IO.File]::ReadAllLines($extensions) -join ' ') -eq 'test.dep@1.0.0' -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\test.main-2.0.0.vsix')) -and
        (Test-Output 'SHA-256 of test.main-2.0.0.vsix is')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# A dependency must come before the extension that needs it, so that VS Code does not get it from the Marketplace
if (Start-Case 'vscode pins with a dependency after its extension stop') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Set-LibPin 'VSCODE_EXTENSIONS' 'MAIN DEP'
    Invoke-Setup @('--yes', '--stop-after', '5') $ZipEnv
    if ($Rc -eq 2 -and (Test-Output 'VSCODE_EXT_MAIN_DEPENDS: DEP must come before MAIN in VSCODE_EXTENSIONS') -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\vscode-1.99.0'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'vscode pins with another commit in the base url stop') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Set-LibPin 'VSCODE_COMMIT' ('f' * 40)
    Invoke-Setup @('--yes', '--stop-after', '5') $ZipEnv
    Assert-Expect 2 'VSCODE_BASE_URL does not contain VSCODE_COMMIT'
}

if (Start-Case 'vscode pins with an extension id that is none stop') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Set-LibPin 'VSCODE_EXT_DEP_ID' 'test dep'
    Invoke-Setup @('--yes', '--stop-after', '5') $ZipEnv
    Assert-Expect 2 'VSCODE_EXT_DEP_ID is not an extension ID (<publisher>.<name>)'
}

# The VS Code part of tool-pins.txt of this repository passes the checks of the script (a dry run only plans)
if (Start-Case 'vscode pins of this repository pass the checks') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Copy-Item -LiteralPath $PinsFile -Destination (Join-Path (Get-LibDir) 'script\tool-pins.txt') -Force
    Invoke-Setup @('--yes', '--dry-run')
    if ($Rc -eq 0 -and (Test-Output '/VSCode-win32-x64-1.148.0.zip (SHA-256 56ee0e1f9bd36c55c84bfc435971c9a95802') -and
        (Test-Output ('[5] plan: code --install-extension cpptools-windows-x64.vsix (ms-vscode.cpptools 1.35.6, ' +
                      'SHA-256 checked)')) -and
        @($Output -split "`r?`n" | Where-Object { $_.StartsWith('[5] plan: code --install-extension ') }).Count -eq 7) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Only the C/C++ extension has a VSIX for each platform; the Windows pins of the others equal the Linux ones
if (Start-Case 'vsix pins of windows equal linux except cpptools') {
    $pins = @{}
    foreach ($line in [System.IO.File]::ReadAllLines($PinsFile)) {
        if ($line -match '^([A-Z0-9_]+)=(.*)$') {
            $pins[$Matches[1]] = $Matches[2]
        }
    }
    $wrong = @()
    foreach ($name in $pins['VSCODE_EXTENSIONS'] -split ' ') {
        foreach ($key in @('FILE', 'SHA256')) {
            $linux = $pins["VSCODE_EXT_${name}_LINUX_X86_64_$key"]
            $windows = $pins["VSCODE_EXT_${name}_WINDOWS_X86_64_$key"]
            if ($null -eq $windows -or (($name -eq 'CPPTOOLS') -eq ($windows -eq $linux))) {
                $wrong += "${name}_$key"
            }
        }
    }
    if ($wrong.Count -eq 0 -and $pins['VSCODE_EXT_CPPTOOLS_WINDOWS_X86_64_FILE'] -eq 'cpptools-windows-x64.vsix') {
        Write-Pass
    } else {
        Write-Fail "wrong: $($wrong -join ' ')"
    }
}

# IDE: CLion from the fixture
if (Start-Case 'clion in a dry run') {
    $custom = Get-CustomArgs 'clion'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Invoke-Setup @('--yes', '--dry-run') $ZipEnv
    if ($Rc -eq 0 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\clion-9.9.9')) -and
        (Test-Output "[5] plan: download $FixZipsUrl/CLion-9.9.9.win.zip (SHA-256 ") -and
        (Test-Output "and extract it to $Dir\tools\clion-9.9.9")) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'clion with stubs') {
    $custom = Get-CustomArgs 'clion'
    Invoke-Setup (@('--yes', '--stop-after', '5') + $custom) $ZipEnv
    $idea = @(Get-ChildItem -LiteralPath (Join-Path $Dir 'repos') -Recurse -Force -Directory -Filter '.idea')
    if ($Rc -eq 0 -and (Test-Path -LiteralPath (Join-Path $Dir 'tools\clion-9.9.9\bin\clion64.exe')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\vscode-1.99.0')) -and $idea.Count -eq 0 -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') "tool.clion=$Dir\tools\clion-9.9.9") -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\CLion-9.9.9.win.zip')) -and
        (Test-Output "[5] CLion 9.9.9 extracted to $Dir\tools\clion-9.9.9, downloads\CLion-9.9.9.win.zip removed")) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'clion wrong hash stops before extracting') {
    $custom = Get-CustomArgs 'clion'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Set-LibPin 'CLION_WINDOWS_X86_64_SHA256' $Zeros
    Invoke-Setup @('--yes', '--stop-after', '5') $ZipEnv
    if ($Rc -eq 2 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\clion-9.9.9')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\CLion-9.9.9.win.zip')) -and
        (Test-Output 'Nothing extracted') -and -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=5')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'clion pins of this repository pass the checks') {
    $custom = Get-CustomArgs 'clion'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Copy-Item -LiteralPath $PinsFile -Destination (Join-Path (Get-LibDir) 'script\tool-pins.txt') -Force
    Invoke-Setup @('--yes', '--dry-run')
    Assert-Expect 0 ('/CLion-2026.3.0.2.win.zip (SHA-256 ' +
                     'aff9b24d4876ac77820a960ecb6d7620faeb6484b4f84113a5d6601847f6e6f0) ' +
                     "and extract it to $Dir\tools\clion-2026.3.0.2")
}

# IDE: MCUXpresso, half-automatic. The IDE goes to <Dir>\nxp (empty until the stub runas.cmd or a test puts it there);
# the runs before step 5 take no --yes, the profile custom asks nothing.
function Get-McuxEnv {
    $mcux = $ZipEnv.Clone()
    $mcux.SB_SETUP_FAKE_MCUXPRESSO_BASE = Join-Path $script:Dir 'nxp'
    $mcux.SB_TEST_MCUX_TEMPLATE = $FixMcuxIde
    return $mcux
}

# The installer of the fixtures in downloads\ of Dir
function Copy-McuxInstaller {
    $null = New-Item -ItemType Directory -Force -Path (Join-Path $script:Dir 'downloads')
    Copy-Item -LiteralPath $FixMcuxInstaller -Destination (Join-Path $script:Dir 'downloads')
}

# True if the stub runas.cmd ran (with <text> in its line; it writes in the code page of the console, so without the
# umlaut of Dir)
function Test-RunAs([string]$Text = 'runas ') {
    $log = "$script:Dir.cmake.log"
    return ((Test-Path -LiteralPath $log) -and [System.IO.File]::ReadAllText($log).Contains($Text))
}

# Steps 0 to 4 with --ide mcuxpresso, without a question
function Invoke-McuxBefore5 {
    Invoke-Setup (@('--stop-after', '4') + (Get-CustomArgs 'mcuxpresso')) (Get-McuxEnv)
}

if (Start-Case 'mcuxpresso with yes from the state stops') {
    Invoke-McuxBefore5
    $first = $Rc
    Invoke-Setup @('--yes') (Get-McuxEnv)
    if ($first -eq 0 -and $Rc -eq 2 -and (Test-Output 'ERROR: --ide mcuxpresso does not work with --yes') -and
        -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=5')) {
        Write-Pass
    } else {
        Write-Fail "rc $first and $Rc"
    }
}

if (Start-Case 'mcuxpresso space on its drive') {
    $mcux = Get-McuxEnv
    $mcux.SB_SETUP_FAKE_MCUXPRESSO_FREE_KB = [string](3 * 1024 * 1024)
    Invoke-Setup (@('--stop-after', '0') + (Get-CustomArgs 'mcuxpresso')) $mcux
    Assert-Expect 2 "[0] ERROR: only 3 GB free on the drive of $Dir\nxp, the MCUXpresso IDE needs 4 GB there"
}

if (Start-Case 'mcuxpresso space of the folder') {
    $mcux = Get-McuxEnv
    $mcux.SB_SETUP_FAKE_FREE_KB = [string](5 * 1024 * 1024)
    Invoke-Setup (@('--stop-after', '0') + (Get-CustomArgs 'mcuxpresso')) $mcux
    Assert-Expect 2 "[0] ERROR: only 5 GB free in $Dir, 6 GB are needed (about 4 GB with the MCUXpresso installer)"
}

if (Start-Case 'mcuxpresso in a dry run') {
    Invoke-McuxBefore5
    Invoke-Setup @('--dry-run') (Get-McuxEnv)
    if ($Rc -eq 0 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'nxp')) -and -not (Test-RunAs) -and
        (Test-Output ("[5] plan: wait for downloads\MCUXpressoIDE_9.9.99.exe (download with an NXP account), check " +
                      "its size $((Get-Item -LiteralPath $FixMcuxInstaller).Length) and SHA-256 " +
                      (Get-Sha256 $FixMcuxInstaller))) -and
        (Test-Output ('[5] plan: after a question run MCUXpressoIDE_9.9.99.exe with administrator rights (UAC), ' +
                      "the license in its window; NXP installs to $Dir\nxp\MCUXpressoIDE_9.9.99"))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Waiting for the download: Enter looks again, q stops; --resume continues there, the installer runs after a y
if (Start-Case 'mcuxpresso waits for the download and continues with resume') {
    Invoke-McuxBefore5
    # q stops at once: the lines after it are not read (no second "not found yet")
    Invoke-Setup @('--stop-after', '5') (Get-McuxEnv) "`nq`n`n`n"
    $first = $Rc
    $waited = ([regex]::Matches($Output, 'MCUXpressoIDE_9\.9\.99\.exe not found yet')).Count -eq 1 -and
              (Test-Log 'Press Enter when the file is there, q stops -> q') -and
              (Test-Output ('[5]   1. sign in at https://www.nxp.com/mcuxpresso/ide and open the downloads ' +
                            'of the IDE')) -and
              (Test-Output "[5]   3. put it into $Dir\downloads") -and
              (Test-Output "[5] $Dir\downloads\MCUXpressoIDE_9.9.99.exe not found yet") -and
              (Test-Output ('[5] ERROR: stopped while waiting for downloads\MCUXpressoIDE_9.9.99.exe; put it there ' +
                            'and continue with: selfbus-setup.cmd --resume')) -and
              (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'option.ide=mcuxpresso') -and
              -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=5')
    Copy-McuxInstaller
    Invoke-Setup @('--resume', '--stop-after', '5') (Get-McuxEnv) "y`n"
    $state = Join-Path $Dir 'setup-state.txt'
    # The installer runs from downloads\ of the case folder, so on the drive of the work folder
    $drive = Split-Path -Qualifier $Dir
    if ($first -eq 2 -and $waited -and $Rc -eq 0 -and (Test-RunAs) -and
        (Test-RunAs "runas MCUXpressoIDE_9.9.99.exe in $drive") -and (Test-RunAs ' with space ') -and
        (Test-RunAs '\downloads\') -and
        (Test-Output '[5] downloads\MCUXpressoIDE_9.9.99.exe: size and SHA-256 match the pins') -and
        (Test-Output "[5] MCUXpresso IDE 9.9.99 installed to $Dir\nxp\MCUXpressoIDE_9.9.99") -and
        (Test-Output "[5] MCUXpresso IDE 9.9.99 in $Dir\nxp\MCUXpressoIDE_9.9.99 (version of ide\plugins") -and
        (Test-FileLine $state 'mcuxpresso.installed=by this setup') -and
        (Test-FileLine $state "tool.mcuxpresso=$Dir\nxp\MCUXpressoIDE_9.9.99") -and
        (Test-FileLine $state 'done=5')) {
        Write-Pass
    } else {
        Write-Fail "rc $first and $Rc"
    }
}

if (Start-Case 'mcuxpresso without input stops while waiting') {
    Invoke-McuxBefore5
    Invoke-Setup @('--stop-after', '5') (Get-McuxEnv)
    Assert-Expect 2 'ERROR: stopped while waiting for downloads\MCUXpressoIDE_9.9.99.exe'
}

# The question before the installer has the default n; Enter or no input runs nothing
if (Start-Case 'mcuxpresso question defaults to no') {
    Invoke-McuxBefore5
    Copy-McuxInstaller
    Invoke-Setup @('--stop-after', '5') (Get-McuxEnv) "`n"
    $enter = $Rc
    $text = Test-Output '[5] ERROR: MCUXpresso IDE not installed: run the installer yourself or answer y'
    $asked = Test-Output 'Run the installer now (administrator rights)? (y/N) [n]:'
    Invoke-Setup @('--stop-after', '5') (Get-McuxEnv)
    if ($enter -eq 2 -and $text -and $asked -and $Rc -eq 2 -and (Test-Output '[5] no answer, taken as no') -and
        -not (Test-RunAs) -and -not (Test-Path -LiteralPath (Join-Path $Dir 'nxp'))) {
        Write-Pass
    } else {
        Write-Fail "rc $enter and $Rc"
    }
}

if (Start-Case 'mcuxpresso wrong size stops before the installer') {
    Invoke-McuxBefore5
    Copy-McuxInstaller
    [System.IO.File]::AppendAllText((Join-Path $Dir 'downloads\MCUXpressoIDE_9.9.99.exe'), 'x')
    Invoke-Setup @('--stop-after', '5') (Get-McuxEnv) "y`n"
    $size = (Get-Item -LiteralPath $FixMcuxInstaller).Length
    if ($Rc -eq 2 -and -not (Test-RunAs) -and -not (Test-Output 'Run the installer now') -and
        (Test-Output ("[5] ERROR: downloads\MCUXpressoIDE_9.9.99.exe has $($size + 1) bytes, expected $size " +
                      '(download not complete or another file). Nothing run'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'mcuxpresso wrong hash stops before the installer') {
    Invoke-McuxBefore5
    Copy-McuxInstaller
    $file = Join-Path $Dir 'downloads\MCUXpressoIDE_9.9.99.exe'
    $bytes = [System.IO.File]::ReadAllBytes($file)
    $bytes[0] = $bytes[0] -bxor 1
    [System.IO.File]::WriteAllBytes($file, $bytes)
    Invoke-Setup @('--stop-after', '5') (Get-McuxEnv) "y`n"
    if ($Rc -eq 2 -and -not (Test-RunAs) -and -not (Test-Output 'Run the installer now') -and
        (Test-Output "[5] ERROR: SHA-256 of downloads\MCUXpressoIDE_9.9.99.exe is $(Get-Sha256 $file), expected") -and
        (Test-Output 'Nothing run; replace it with the file from NXP')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# A link in downloads\ could point elsewhere after the check; only with the right to create symbolic links
if (Start-Case 'mcuxpresso link in downloads is refused') {
    Invoke-McuxBefore5
    $null = New-Item -ItemType Directory -Force -Path (Join-Path $Dir 'downloads')
    $link = Join-Path $Dir 'downloads\MCUXpressoIDE_9.9.99.exe'
    $linked = $true
    try {
        $null = New-Item -ItemType SymbolicLink -Path $link -Target $FixMcuxInstaller -ErrorAction Stop
    } catch {
        $linked = $false
    }
    if (-not $linked) {
        Write-Skip 'no right to create a symbolic link (developer mode or administrator)'
    } else {
        try {
            Invoke-Setup @('--stop-after', '5') (Get-McuxEnv) "y`n"
            Assert-Expect 2 '[5] ERROR: downloads\MCUXpressoIDE_9.9.99.exe is a link; copy the file itself into'
        } finally {
            # The link itself, not the installer of the fixtures; a failure is a warning and does not end the run
            $entry = Get-Item -LiteralPath $link -Force -ErrorAction SilentlyContinue
            $reason = 'it is still there'
            try {
                if ($null -ne $entry) {
                    $entry.Delete()
                }
            } catch {
                $reason = $_.Exception.Message
            }
            if ($null -eq (Get-Item -LiteralPath $link -Force -ErrorAction SilentlyContinue)) {
                [Console]::Out.WriteLine("      removed the link $link to $FixMcuxInstaller")
            } else {
                [Console]::Out.WriteLine("warning: could not remove the link ${link}: $reason")
            }
        }
    }
}

if (Start-Case 'mcuxpresso installer that installs nothing stops') {
    Invoke-McuxBefore5
    Copy-McuxInstaller
    $mcux = Get-McuxEnv
    $mcux.SB_TEST_RUNAS_RC = '1'
    Invoke-Setup @('--stop-after', '5') $mcux "y`n"
    if ($Rc -eq 2 -and (Test-RunAs) -and
        (Test-Output ("[5] ERROR: the installer ended with 1, but $Dir\nxp\MCUXpressoIDE_9.9.99\ide\" +
                      'mcuxpressoidec.exe is missing (license not accepted, installation failed or another folder ' +
                      'chosen)')) -and
        -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=5')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# An installed IDE of the pinned version: no download, no question, no installer
if (Start-Case 'mcuxpresso installed before is kept') {
    Invoke-McuxBefore5
    New-McuxInstall (Join-Path $Dir 'nxp\MCUXpressoIDE_9.9.99') '9.9 [Build 99]'
    Invoke-Setup @('--stop-after', '5') (Get-McuxEnv)
    $state = Join-Path $Dir 'setup-state.txt'
    if ($Rc -eq 0 -and -not (Test-RunAs) -and -not (Test-Output 'NXP account') -and
        (Test-Output "[5] MCUXpresso IDE 9.9.99 already in $Dir\nxp\MCUXpressoIDE_9.9.99, nothing installed") -and
        (Test-FileLine $state 'mcuxpresso.installed=before this setup') -and
        (Test-FileLine $state 'ide.version=MCUXpresso IDE 9.9.99')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# The folder of the pinned version holds another build: nothing is changed
if (Start-Case 'mcuxpresso of another build stops') {
    Invoke-McuxBefore5
    New-McuxInstall (Join-Path $Dir 'nxp\MCUXpressoIDE_9.9.99') '9.9 [Build 98]'
    Invoke-Setup @('--stop-after', '5') (Get-McuxEnv)
    if ($Rc -eq 2 -and -not (Test-RunAs) -and
        (Test-Output ("[5] ERROR: $Dir\nxp\MCUXpressoIDE_9.9.99 holds the MCUXpresso IDE 9.9.98, expected 9.9.99; " +
                      'nothing changed'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Pins of the MCUXpresso installer: each wrong value stops before anything is looked for
if (Start-Case 'mcuxpresso pins are checked') {
    $bad = @(
        'MCUXPRESSO_WINDOWS_X86_64_SIZE||missing value for MCUXPRESSO_WINDOWS_X86_64_SIZE'
        'MCUXPRESSO_WINDOWS_X86_64_SIZE|1.1G|MCUXPRESSO_WINDOWS_X86_64_SIZE is not a size in bytes'
        'MCUXPRESSO_WINDOWS_X86_64_SHA256|ABC|MCUXPRESSO_WINDOWS_X86_64_SHA256 is not a SHA-256'
        'MCUXPRESSO_WINDOWS_X86_64_FILE|ide.exe|MCUXPRESSO_WINDOWS_X86_64_FILE is not a file name with'
        'MCUXPRESSO_VERSION|9.9.x|MCUXPRESSO_VERSION is not a version of digits and dots'
    )
    Invoke-McuxBefore5
    $wrong = @()
    foreach ($line in $bad) {
        $parts = $line.Split('|')
        Copy-Item -LiteralPath (Join-Path $FixLib 'script\tool-pins.txt') -Destination (
            Join-Path (Get-LibDir) 'script\tool-pins.txt') -Force
        Set-LibPin $parts[0] $parts[1]
        Invoke-Setup @('--stop-after', '5') (Get-McuxEnv)
        if ($Rc -ne 2 -or -not (Test-Output $parts[2])) {
            $wrong += "$($parts[0])=$($parts[1]) (rc $Rc)"
        }
    }
    if ($wrong.Count -eq 0) {
        Write-Pass
    } else {
        Write-Fail "not stopped: $($wrong -join ', ')"
    }
}

# The pins of this repository: name, size and hash of the Windows installer, read by step 5
if (Start-Case 'mcuxpresso pins of this repository pass the checks') {
    Invoke-McuxBefore5
    Copy-Item -LiteralPath $PinsFile -Destination (Join-Path (Get-LibDir) 'script\tool-pins.txt') -Force
    Invoke-Setup @('--dry-run') (Get-McuxEnv)
    Assert-Expect 0 ('[5] plan: wait for downloads\MCUXpressoIDE_25.6.136.exe (download with an NXP account), check ' +
                     'its size 1119400408 and SHA-256 5dd9d2dd50e24967ff4fc672f050e4ce63d96a5fb82f50a59d83f0f7c2ab0854')
}

# MCUXpresso workspace: steps 0 to 5 with an IDE installed before, the stub mcux.cmd as mcuxpressoidec.exe
function Invoke-McuxWorkspace([hashtable]$Extra = @{}, [string[]]$Arguments = @('--stop-after', '5')) {
    $mcux = Get-McuxEnv
    foreach ($key in $Extra.Keys) {
        $mcux[$key] = $Extra[$key]
    }
    if (-not (Test-Path -LiteralPath (Join-Path $script:Dir 'nxp\MCUXpressoIDE_9.9.99'))) {
        New-McuxInstall (Join-Path $script:Dir 'nxp\MCUXpressoIDE_9.9.99') '9.9 [Build 99]'
    }
    Invoke-Setup ($Arguments + (Get-CustomArgs 'mcuxpresso')) $mcux
}

# Lines of the stub mcux.cmd in SB_TEST_LOG
function Get-McuxCalls {
    $log = "$script:Dir.cmake.log"
    if (-not (Test-Path -LiteralPath $log)) {
        return @()
    }
    return @([System.IO.File]::ReadAllLines($log) | Where-Object { $_.StartsWith('mcux ') })
}

if (Start-Case 'mcuxpresso workspace imports the projects without a copy') {
    Invoke-McuxWorkspace
    $ws = Join-Path $Dir 'workspace\mcuxpresso-ws'
    $calls = @(Get-McuxCalls)
    $projects = Join-Path $ws '.metadata\.plugins\org.eclipse.core.resources\.projects'
    $made = @(Get-ChildItem -LiteralPath $projects -Directory -Name -ErrorAction SilentlyContinue | Sort-Object)
    $inWs = @(Get-ChildItem -LiteralPath $ws -Force -Name | Sort-Object) -join ' '
    if ($Rc -eq 0 -and $calls.Count -eq 1 -and ([regex]::Matches($calls[0], ' -import ')).Count -eq 4 -and
        $calls[0].Contains('-nosplash --launcher.suppressErrors -application ' +
                           'org.eclipse.cdt.managedbuilder.core.headlessbuild -data ') -and
        ($made -join ' ') -eq 'CMSIS_CORE_LPC11xx logger out8-bcu1 sblib' -and $inWs -eq '.metadata projects.txt' -and
        (Test-Output "[5] importing sblib CMSIS_CORE_LPC11xx logger out8-bcu1 into $ws (without a copy)") -and
        (Test-Log '(time limit 900 s)') -and (Get-RepoChanges) -eq '' -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=5')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, $($calls.Count) calls, projects: $($made -join ' '), workspace: $inWs"
    }
}

# A project in the workspace already is not imported again (the IDE would refuse or copy it)
if (Start-Case 'mcuxpresso workspace again imports nothing') {
    Invoke-McuxWorkspace
    $first = $Rc
    Invoke-McuxWorkspace @{} @('--restart', '--stop-after', '5')
    $calls = @(Get-McuxCalls)
    if ($first -eq 0 -and $Rc -eq 0 -and $calls.Count -eq 1 -and
        (Test-Output '[5] project sblib is in the workspace already') -and
        (Test-Output '[5] project logger is in the workspace already') -and
        (Test-Output '[5] project out8-bcu1 is in the workspace already') -and -not (Test-Output '[5] importing')) {
        Write-Pass
    } else {
        Write-Fail "rc $first and $Rc, $($calls.Count) calls"
    }
}

# The IDE rewrites the .cproject files at the import: the setup resets them, the repositories stay clean
if (Start-Case 'mcuxpresso import resets the .cproject rewrites') {
    Invoke-McuxWorkspace @{ SB_TEST_MCUX_REWRITE = '1' }
    if ($Rc -eq 0 -and (Get-RepoChanges) -eq '' -and
        (Test-Output '[5] reset the import change of sblib/.cproject') -and
        (Test-Output '[5] reset the import change of vendor/CMSIS_CORE_LPC11xx/.cproject') -and
        (Test-Output '[5] reset the import change of logging/.cproject') -and
        (Test-Output '[5] reset the import change of actuators/outputs/out8-bcu1/.cproject')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, changes: $(Get-RepoChanges)"
    }
}

# A .cproject with changes of the developer is not reset, the others are
if (Start-Case 'mcuxpresso import keeps own .cproject changes') {
    Invoke-McuxBefore5
    $own = Join-Path (Get-LibDir) 'sblib\.cproject'
    [System.IO.File]::AppendAllText($own, "<!-- my change -->`n")
    Invoke-McuxWorkspace @{ SB_TEST_MCUX_REWRITE = '1' }
    $text = [System.IO.File]::ReadAllText($own)
    if ($Rc -eq 0 -and $text.Contains('<!-- my change -->') -and $text.Contains('rewritten by the IDE') -and
        (Get-RepoChanges).Trim() -eq 'M sblib/.cproject' -and
        (Test-Output '[5] WARNING: sblib/.cproject has changes of your own; the setup does not reset it') -and
        -not (Test-Output 'reset the import change of sblib/.cproject') -and
        (Test-Output '[5] reset the import change of logging/.cproject')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, changes: $(Get-RepoChanges)"
    }
}

if (Start-Case 'mcuxpresso import that fails stops') {
    Invoke-McuxWorkspace @{ SB_TEST_MCUX_RC = '3'; SB_TEST_MCUX_REWRITE = '1' }
    if ($Rc -eq 2 -and (Get-RepoChanges) -eq '' -and
        (Test-Output ("[5] ERROR: the import into $Dir\workspace\mcuxpresso-ws ended with the exit code 3, see " +
                      'setup.log')) -and
        -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=5')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, changes: $(Get-RepoChanges)"
    }
}

# The time limit ends the IDE with its child processes
if (Start-Case 'mcuxpresso import time limit') {
    $watch = [System.Diagnostics.Stopwatch]::StartNew()
    Invoke-McuxWorkspace @{ SB_TEST_MCUX_SLEEP = '60'; SB_SETUP_FAKE_MCUXPRESSO_TIMEOUT = '3' }
    $seconds = $watch.Elapsed.TotalSeconds
    if ($Rc -eq 2 -and $seconds -lt 50 -and
        (Test-Output "[5] ERROR: the import into $Dir\workspace\mcuxpresso-ws hit the time limit of 3 s") -and
        (Test-Log 'hit the time limit of 3 s, ended')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc after $([int]$seconds) s"
    }
}

# workspace\mcuxpresso.cmd: ASCII, loads selfbus-env.cmd, starts the IDE with the workspace without waiting
if (Start-Case 'mcuxpresso starter') {
    Invoke-McuxWorkspace
    $mcuxCmd = Join-Path $Dir 'workspace\mcuxpresso.cmd'
    $bytes = @()
    if (Test-Path -LiteralPath $mcuxCmd) {
        $bytes = @([System.IO.File]::ReadAllBytes($mcuxCmd) | Where-Object { $_ -gt 127 })
    }
    if ($Rc -eq 0 -and $bytes.Count -eq 0 -and (Test-FileLine $mcuxCmd 'call "%~dp0..\selfbus-env.cmd"') -and
        (Test-FileLine $mcuxCmd ('start "" "%~dp0..\nxp\MCUXpressoIDE_9.9.99\ide\mcuxpressoide.exe" -data ' +
                                 '"%~dp0mcuxpresso-ws" %*'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'mcuxpresso workspace in a dry run') {
    Invoke-McuxWorkspace @{} @('--stop-after', '4')
    Invoke-Setup @('--dry-run') (Get-McuxEnv)
    if ($Rc -eq 0 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'workspace')) -and
        @(Get-McuxCalls).Count -eq 0 -and
        (Test-Output ('[5] plan: workspace\mcuxpresso-ws\: import sblib, vendor\CMSIS_CORE_LPC11xx, logging and ' +
                      'out8-bcu1 headless without a copy'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Workspace in workspace\ of the setup folder: starters, VS Code workspace, tasks and launch configuration
if (Start-Case 'vscode workspace') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '5') + $custom) $ZipEnv
    $ws = Join-Path $Dir 'workspace'
    $lib = Get-LibDir
    $apps = Join-Path $Dir 'repos\software-arm-incubation'
    $workspace = Read-Json (Join-Path $ws 'selfbus.code-workspace')
    $tasks = Read-Json (Join-Path $ws '.vscode\tasks.json')
    $launch = Read-Json (Join-Path $ws '.vscode\launch.json')
    $elf = '${command:cmake.launchTargetPath}'
    $openocd = Join-Path $Dir 'tools\openocd-0.12.0-7'
    $projects = @("$apps\actuators\outputs\out8-bcu1", "$lib\examples\rp2350-smoke", "$lib\examples\rp2350-knx-bcu1")
    $ok = $Rc -eq 0 -and $null -ne $workspace -and $null -ne $tasks -and $null -ne $launch
    if ($ok) {
        $settings = $workspace.settings
        $debug = @($launch.configurations)
        $ok = ((@($workspace.folders | ForEach-Object { $_.name }) -join ' ') -eq
               'out8-bcu1 rp2350-smoke rp2350-knx-bcu1 software-arm-lib software-arm-incubation selfbus-setup') -and
              ((@($workspace.folders | ForEach-Object { $_.path }) -join '|') -eq
               (($projects + @($lib, $apps, '.')) -join '|')) -and
              $settings['cmake.useCMakePresets'] -eq 'auto' -and $settings['cmake.configureOnOpen'] -eq $false -and
              $settings['cmake.cmakePath'] -eq "$Dir\tools\cmake-9.9.9\bin\cmake.exe" -and
              -not $settings.Contains('files.exclude') -and
              ((@($settings['C_Cpp.default.compileCommands']) -join '|') -eq
               (@($projects | ForEach-Object { "$_\cmake-build\rp2350-pico2\compile_commands.json" }) -join '|')) -and
              @($tasks.tasks).Count -eq 2 -and
              $tasks.tasks[0].command -eq "$Dir\tools\picotool-2.2.0\picotool\picotool.exe" -and
              (@($tasks.tasks[0].args) -join ' ') -eq "load -x $elf" -and $tasks.tasks[0].type -eq 'process' -and
              $tasks.tasks[1].command -eq "$openocd\bin\openocd.exe" -and
              (@($tasks.tasks[1].args) -join '|') -eq
                  "-s|$openocd\openocd\scripts|-f|$lib\openocd\sbdap_pico2.cfg|-c|program {$elf} verify reset exit" -and
              $debug.Count -eq 1 -and $debug[0].type -eq 'cortex-debug' -and $debug[0].servertype -eq 'openocd' -and
              $debug[0].executable -eq $elf -and $debug[0].serverpath -eq "$openocd\bin\openocd.exe" -and
              (@($debug[0].configFiles) -join '|') -eq "$lib\openocd\sbdap_pico2.cfg" -and
              (@($debug[0].searchDir) -join '|') -eq "$openocd\openocd\scripts" -and
              $debug[0].gdbPath -eq "$Dir\tools\arm-gnu-toolchain-14.2.rel1\bin\arm-none-eabi-gdb.exe" -and
              $debug[0].armToolchainPath -eq "$Dir\tools\arm-gnu-toolchain-14.2.rel1\bin" -and
              $debug[0].runToEntryPoint -eq 'main' -and $debug[0].cwd -eq $lib -and
              (Get-RepoChanges) -eq '' -and
              (Test-Output "[5] wrote $ws\code.cmd, selfbus.code-workspace, .vscode\tasks.json and .vscode\launch.json")
    }
    if ($ok) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
    $WorkspaceDir = $Dir
}

if (Start-Case 'vscode workspace without rp and debug') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '5', '--no-rp', '--no-debug') + $custom) $ZipEnv
    $ws = Join-Path $Dir 'workspace'
    $workspace = Read-Json (Join-Path $ws 'selfbus.code-workspace')
    $tasks = Read-Json (Join-Path $ws '.vscode\tasks.json')
    $launch = Read-Json (Join-Path $ws '.vscode\launch.json')
    $out8 = Join-Path $Dir 'repos\software-arm-incubation\actuators\outputs\out8-bcu1'
    if ($Rc -eq 0 -and $null -ne $workspace -and $null -ne $tasks -and $null -ne $launch -and
        (@($workspace.folders | ForEach-Object { $_.name }) -join ' ') -eq
            'out8-bcu1 software-arm-lib software-arm-incubation selfbus-setup' -and
        (@($workspace.settings['C_Cpp.default.compileCommands']) -join '|') -eq
            "$out8\cmake-build\arm\compile_commands.json" -and
        @($tasks.tasks).Count -eq 0 -and @($launch.configurations).Count -eq 0) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'vscode workspace without debug') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '5', '--no-debug') + $custom) $ZipEnv
    $tasks = Read-Json (Join-Path $Dir 'workspace\.vscode\tasks.json')
    $launch = Read-Json (Join-Path $Dir 'workspace\.vscode\launch.json')
    if ($Rc -eq 0 -and $null -ne $tasks -and $null -ne $launch -and @($tasks.tasks).Count -eq 1 -and
        $tasks.tasks[0].label -eq 'RP2350: flash over USB (BOOTSEL, picotool load -x)' -and
        @($launch.configurations).Count -eq 0) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'workspace leaves out projects without presets') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    $smoke = Join-Path (Get-LibDir) 'examples\rp2350-smoke'
    Remove-Item -LiteralPath (Join-Path $smoke 'CMakePresets.json')
    Invoke-Setup @('--yes', '--stop-after', '5') $ZipEnv
    $workspace = Read-Json (Join-Path $Dir 'workspace\selfbus.code-workspace')
    if ($Rc -eq 0 -and $null -ne $workspace -and
        (Test-Output "WARNING: $smoke has no CMakePresets.json, it is not a folder of the workspace") -and
        (@($workspace.folders | ForEach-Object { $_.name }) -join ' ') -eq
            'out8-bcu1 rp2350-knx-bcu1 software-arm-lib software-arm-incubation selfbus-setup' -and
        @($workspace.settings['C_Cpp.default.compileCommands']).Count -eq 2) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# The starter loads selfbus-env.cmd and starts code.cmd of VS Code with the workspace, also from a folder with ( ) &
# in its path; selfbus-env.cmd is a stub here (step 7 writes the real one)
if (Start-Case 'vscode starter in a folder with ( ) &') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '5') + $custom) $ZipEnv
    $setupRc = $Rc
    New-TextFile (Join-Path $Dir 'selfbus-env.cmd') "@echo off`r`nset `"ARM_TOOLCHAIN_PATH=marker-arm`"`r`n"
    $starterFile = Join-Path $Dir 'workspace\code.cmd'
    $ascii = (Test-Path -LiteralPath $starterFile) -and
             @([System.IO.File]::ReadAllBytes($starterFile) | Where-Object { $_ -gt 127 }).Count -eq 0
    Invoke-Cmd $starterFile
    $log = Join-Path $Dir 'tools\vscode-1.99.0\data\start.log'
    $lines = @()
    if (Test-Path -LiteralPath $log) {
        $lines = @([System.IO.File]::ReadAllLines($log))
    }
    if ($setupRc -eq 0 -and $ascii -and $Rc -eq 0 -and $lines.Count -eq 2 -and $lines[0].StartsWith('start "') -and
        $lines[0].EndsWith('\workspace\selfbus.code-workspace"') -and $lines[0].Contains('(-)-&') -and
        $lines[1] -eq 'env ARM_TOOLCHAIN_PATH=marker-arm') {
        Write-Pass
    } else {
        Write-Fail "rc $setupRc and $Rc, start.log: $($lines -join ' | ')"
    }
}

if (Start-Case 'vscode starter without selfbus-env.cmd') {
    if (-not (Test-Path variable:WorkspaceDir)) {
        Write-Fail 'needs the test vscode workspace'
    } else {
        $Dir = $WorkspaceDir
        $Out = "$Dir.starter.out"
        Invoke-Cmd (Join-Path $Dir 'workspace\code.cmd')
        if ($Rc -eq 1 -and (Test-Output 'selfbus-env.cmd is missing in the setup folder, run selfbus-setup.cmd') -and
            -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\vscode-1.99.0\data\start.log'))) {
            Write-Pass
        } else {
            Write-Fail "rc $Rc"
        }
    }
}

# CLion is not started in a test (its starter only starts the window); the starter names its program relative to the
# setup folder and holds only ASCII
if (Start-Case 'clion starter') {
    $custom = Get-CustomArgs 'clion'
    Invoke-Setup (@('--yes', '--stop-after', '5') + $custom) $ZipEnv
    $starterFile = Join-Path $Dir 'workspace\clion.cmd'
    $lines = @()
    if (Test-Path -LiteralPath $starterFile) {
        $lines = @([System.IO.File]::ReadAllLines($starterFile))
    }
    $expected = @(
        '@echo off'
        'rem Starts CLion with the tools of selfbus-env.cmd, written by selfbus-setup.ps1'
        'setlocal'
        'if exist "%~dp0..\selfbus-env.cmd" goto start'
        'echo selfbus-env.cmd is missing in the setup folder, run selfbus-setup.cmd to the end first 1>&2'
        'exit /b 1'
        ':start'
        'call "%~dp0..\selfbus-env.cmd"'
        'start "" "%~dp0..\tools\clion-9.9.9\bin\clion64.exe" %*'
    )
    if ($Rc -eq 0 -and ($lines -join "`n") -ceq ($expected -join "`n") -and
        @([System.IO.File]::ReadAllBytes($starterFile) | Where-Object { $_ -gt 127 }).Count -eq 0 -and
        (Test-Path -LiteralPath (Join-Path $Dir 'workspace\..\tools\clion-9.9.9\bin\clion64.exe')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'workspace\.vscode')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'workspace\code.cmd')) -and
        (Test-Output "[5] wrote $starterFile")) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'workspace in a dry run') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '4') + $custom) $ZipEnv
    Invoke-Setup @('--yes', '--dry-run') $ZipEnv
    if ($Rc -eq 0 -and -not (Test-Path -LiteralPath (Join-Path $Dir 'workspace')) -and
        (Test-Output ("[5] plan: write $Dir\workspace\code.cmd, selfbus.code-workspace, .vscode\tasks.json and " +
                      '.vscode\launch.json'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Build check with the stub cmake.cmd: report, environment files, state
if (Start-Case 'build check reports missing build-lpc.cmake') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) $BuildEnv
    Move-Item -LiteralPath (Join-Path (Get-LibDir) 'script\build-lpc.cmake') `
              -Destination (Join-Path $Dir 'build-lpc.off')
    Invoke-Setup @('--yes') $BuildEnv
    $report = Join-Path $Dir 'setup-report.txt'
    if ($Rc -eq 5 -and (Test-Output '(a) FAIL: no script/build-lpc.cmake in the library of the profile custom') -and
        (Test-FileLine $report '  7a  FAIL') -and
        (Test-FileLine $report 'The build check failed: fix the FAIL items first')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'build check with stubs') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes') + $custom) $BuildEnv
    $report = Join-Path $Dir 'setup-report.txt'
    $cmakeLog = "$Dir.cmake.log"
    $arm = "$Dir\tools\arm-gnu-toolchain-14.2.rel1".Replace('\', '/')
    $image = Join-Path $Dir ('repos\software-arm-incubation\actuators\outputs\out8-bcu1\cmake-build\arm\Release\' +
                             'out8-bcu1.bin')
    $bin = 'missing'
    if (Test-Path -LiteralPath $image) {
        $bin = Get-Sha256 $image
    }
    $calls = ''
    if (Test-Path -LiteralPath $cmakeLog) {
        $calls = [System.IO.File]::ReadAllText($cmakeLog)
    }
    if ($Rc -eq 0 -and (Test-Output 'setup finished: all checks PASS') -and
        $calls.Contains('-P script/build-lpc.cmake') -and $calls.Contains('tools/arm-gnu-toolchain-14.2.rel1"') -and
        $calls.Contains('tools/ninja-1.12.1/ninja.exe"') -and
        $calls.Contains('env SOURCE_DATE_EPOCH=1735689600 ARM_TOOLCHAIN_PATH=' + [Environment]::NewLine) -and
        $calls.Contains('--workflow --preset build-arm-all --fresh') -and
        (Test-FileLine $report '  7a  PASS') -and (Test-FileLine $report '  7b  PASS') -and
        (Test-FileLine $report '  7c  SKIP (no --with-host-tests)') -and
        (Test-FileLine $report '  7d  PASS') -and (Test-FileLine $report '  7e  SKIP (no --with-host-tests)') -and
        (Test-FileLine $report '  7f  PASS') -and (Test-FileLine $report '  7g  PASS') -and
        (Test-FileLine $report '  7h  SKIP (no --probe-check)') -and
        (Test-FileLine $report '  GDB:      GNU gdb test 15.2') -and
        (Test-FileLine $report ('  USB:      no probe plugged in (SBDAP 1209:da42, Raspberry Pi Debug Probe ' +
                                '2e8a:000c)')) -and
        $calls.Contains('openocd --version') -and
        (Test-FileLine $report '  7i  SKIP (--ide none)') -and (Test-FileLine $report '  none (--ide none)') -and
        (Test-FileLine $report '  7j  SKIP (no --ide mcuxpresso)') -and
        (Test-FileLine $report "$bin  Release/out8-bcu1.bin") -and
        (Test-FileLine $report 'SOURCE_DATE_EPOCH: 1735689600') -and
        (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=7') -and
        (Test-Path -LiteralPath (Join-Path $Dir 'selfbus-env.ps1')) -and
        (Test-Path -LiteralPath (Join-Path $Dir 'selfbus-env.cmd'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
    $BuiltDir = $Dir
}

# Build check with an IDE: 7i starts it with --version (the stubs), compares it with the pins and checks the files in
# workspace\; the report names the IDE
if (Start-Case 'build check with vscode') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes') + $custom) $BuildEnv
    $report = Join-Path $Dir 'setup-report.txt'
    $ws = Join-Path $Dir 'workspace'
    if ($Rc -eq 0 -and (Test-FileLine $report '  7i  PASS') -and (Test-Output '[7] (i) PASS') -and
        (Test-Output "[7] (i) VS Code 1.99.0, commit $FixVscodeCommit") -and
        (Test-Output '[7] (i) workspace files are valid JSON') -and
        (Test-FileLine $report ("  VS Code:    1.99.0, commit $FixVscodeCommit, portable mode, settings and " +
                                "extensions in data\ ($Dir\tools\vscode-1.99.0)")) -and
        (Test-FileLine $report '  Extensions: test.dep@1.0.0, test.main@2.0.0') -and
        (Test-FileLine $report "  Start:      $ws\code.cmd (loads selfbus-env.cmd)") -and
        (Test-FileLine $report ('  Flash:      tasks "RP2350: flash over USB (BOOTSEL, picotool load -x)" and ' +
                                '"RP2350: flash over the probe (OpenOCD program)", for the launch target of ' +
                                'CMake Tools')) -and
        (Test-FileLine $report ('  Debug:      "RP2350: debug over the probe (Cortex-Debug, OpenOCD)": manual, needs ' +
                                'the board')) -and
        (Test-FileLine $report "  Start VS Code: `"$ws\code.cmd`"") -and
        (Test-Output "Start VS Code: `"$ws\code.cmd`"")) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# The runtime of CLion may write warnings before the version line: 7i finds it in any line
if (Start-Case 'clion version line after warnings') {
    $custom = Get-CustomArgs 'clion'
    $noise = $BuildEnv.Clone()
    $noise.SB_TEST_CLION_NOISE = '1'
    Invoke-Setup (@('--yes') + $custom) $noise
    if ($Rc -eq 0 -and (Test-Output '[7] (i) CLion 9.9.9') -and (Test-Log '(time limit 120 s)') -and
        (Test-FileLine (Join-Path $Dir 'setup-report.txt') '  7i  PASS') -and -not (Test-Output 'OpenJDK 64-Bit')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'build check with clion') {
    $custom = Get-CustomArgs 'clion'
    Invoke-Setup (@('--yes') + $custom) $BuildEnv
    $report = Join-Path $Dir 'setup-report.txt'
    if ($Rc -eq 0 -and (Test-FileLine $report '  7i  PASS') -and (Test-Output '[7] (i) CLion 9.9.9') -and
        (Test-FileLine $report "  CLion:      CLion 9.9.9 ($Dir\tools\clion-9.9.9)") -and
        (Test-FileLine $report ("  Start:      $Dir\workspace\clion.cmd (loads selfbus-env.cmd, so CLion finds " +
                                'CMake, Ninja and the toolchains)')) -and
        (Test-FileLine $report "  Start CLion: `"$Dir\workspace\clion.cmd`"") -and
        -not (Test-Output 'JSON')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Build check with MCUXpresso: the IDE installed before in <Dir>\nxp, the stubs for cmake and mcuxpressoidec.exe
function Invoke-McuxBuild([hashtable]$Extra = @{}, [string[]]$Arguments = @()) {
    $mcux = $BuildEnv.Clone()
    $mcux.SB_SETUP_FAKE_MCUXPRESSO_BASE = Join-Path $script:Dir 'nxp'
    $mcux.USERPROFILE = Join-Path $script:Dir 'profile'
    foreach ($key in $Extra.Keys) {
        $mcux[$key] = $Extra[$key]
    }
    if (-not (Test-Path -LiteralPath (Join-Path $script:Dir 'nxp\MCUXpressoIDE_9.9.99'))) {
        New-McuxInstall (Join-Path $script:Dir 'nxp\MCUXpressoIDE_9.9.99') '9.9 [Build 99]'
    }
    Invoke-Setup ($Arguments + (Get-CustomArgs 'mcuxpresso')) $mcux
}

if (Start-Case 'build check with mcuxpresso') {
    $null = New-Item -ItemType Directory -Force -Path (Join-Path $Dir 'nxp\LinkServer_9.9.1'),
                                                     (Join-Path $Dir 'profile\.eclipse')
    Invoke-McuxBuild
    $report = Join-Path $Dir 'setup-report.txt'
    $ide = "$Dir\nxp\MCUXpressoIDE_9.9.99"
    $builds = @(Get-McuxCalls | Where-Object { $_.Contains(' -cleanBuild ') })
    $lines = @()
    if (Test-Path -LiteralPath $report) {
        $lines = @([System.IO.File]::ReadAllLines($report))
    }
    $notIn = [array]::IndexOf($lines, 'Not in the folder:')
    if ($Rc -eq 0 -and $builds.Count -eq 3 -and $builds[0].EndsWith(' -cleanBuild CMSIS_CORE_LPC11xx/Release') -and
        $builds[1].EndsWith(' -cleanBuild sblib/Release') -and
        $builds[2].EndsWith(' -cleanBuild "out8-bcu1/Release o8 4t"') -and
        (Test-Output '[7] (i) MCUXpresso IDE 9.9.99 in ') -and
        (Test-Output '[7] (j) MCUXpresso headless -cleanBuild out8-bcu1/Release o8 4t') -and
        (Test-Output '[7] (j) git status of the library and the apps: no changes') -and
        (Test-Output '[7] (j) PASS') -and (Test-FileLine $report '  7i  PASS') -and
        (Test-FileLine $report '  7j  PASS') -and
        (Test-FileLine $report "  MCUXpresso: MCUXpresso IDE 9.9.99 ($ide), installed before this setup") -and
        (Test-FileLine $report ('  Build:      7j builds CMSIS_CORE_LPC11xx/Release, sblib/Release, ' +
                                'out8-bcu1/Release o8 4t headless')) -and
        $notIn -gt 0 -and $lines[$notIn + 1] -eq "  ${ide}: MCUXpresso IDE, installed before this setup" -and
        $lines[$notIn + 2] -eq ("    remove it in the Windows settings (Apps, `"MCUXpresso IDE`") or with " +
                                "$ide\unins000.exe") -and
        (Test-FileLine $report "  Other folders in $Dir\nxp: LinkServer_9.9.1") -and
        (Test-FileLine $report "  Folders of the IDE in your user profile: $Dir\profile\.eclipse") -and
        (Test-FileLine $report "  Start MCUXpresso: `"$Dir\workspace\mcuxpresso.cmd`"") -and
        (Get-RepoChanges) -eq '') {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, $($builds.Count) builds, changes: $(Get-RepoChanges)"
    }
}

# Each way a build of the IDE can fail makes 7j FAIL and the setup end with 5
if (Start-Case 'mcuxpresso build results') {
    $bad = @(
        'Build Finished. 2 errors, 0 warnings. (took 1s)|(j) FAIL: CMSIS_CORE_LPC11xx/Release: 2 errors, see setup.log'
        'Build Failed.|(j) FAIL: CMSIS_CORE_LPC11xx/Release: Build Failed, see setup.log'
        ('nothing built|(j) FAIL: CMSIS_CORE_LPC11xx/Release ended with the exit code 0, 0 build results, see ' +
         'setup.log')
    )
    Invoke-McuxBuild @{} @('--stop-after', '6')
    $wrong = @()
    foreach ($line in $bad) {
        $parts = $line.Split('|')
        Invoke-McuxBuild @{ SB_TEST_MCUX_RESULT = $parts[0] } @('--restart')
        if ($Rc -ne 5 -or -not (Test-Output "[7] $($parts[1])") -or
            -not (Test-FileLine (Join-Path $Dir 'setup-report.txt') '  7j  FAIL')) {
            $wrong += "'$($parts[0])' (rc $Rc)"
        }
    }
    if ($wrong.Count -eq 0) {
        Write-Pass
    } else {
        Write-Fail "not FAIL: $($wrong -join ', ')"
    }
}

if (Start-Case 'mcuxpresso build exit code fails 7j') {
    Invoke-McuxBuild @{} @('--stop-after', '6')
    Invoke-McuxBuild @{ SB_TEST_MCUX_RC = '1' }
    Assert-Expect 5 '[7] (j) FAIL: sblib/Release ended with the exit code 1, 1 build results, see setup.log'
}

# The rewrites of the IDE at the builds are reset, the build check passes
if (Start-Case 'mcuxpresso build resets the .cproject rewrites') {
    Invoke-McuxBuild @{ SB_TEST_MCUX_REWRITE = '1' }
    if ($Rc -eq 0 -and (Get-RepoChanges) -eq '' -and
        (Test-Output '[7] reset the build change of sblib/.cproject') -and
        (Test-Output '[7] reset the build change of actuators/outputs/out8-bcu1/.cproject') -and
        (Test-Output '[7] (j) PASS')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc, changes: $(Get-RepoChanges)"
    }
}

# Files that the build leaves in the repositories make 7j FAIL; they are listed and kept
if (Start-Case 'mcuxpresso build with changes in the repositories fails 7j') {
    Invoke-McuxBuild @{ SB_TEST_MCUX_DIRTY = '1' }
    if ($Rc -eq 5 -and (Test-FileLine (Join-Path $Dir 'setup-report.txt') '  7j  FAIL') -and
        (Test-Output '[7] (j) FAIL: the repositories have changes after the build (git status --porcelain):') -and
        (Test-Output '[7] (j)   lib:  ?? sblib/stray.txt') -and
        (Test-Output '[7] (j)   apps: ?? actuators/outputs/out8-bcu1/stray.txt') -and
        (Test-Path -LiteralPath (Join-Path (Get-LibDir) 'sblib\stray.txt'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# A .cproject with changes of the developer before the build is not reset and is marked in the list of 7j
# 7i finds the IDE of the pinned version: another build in its folder (an update after step 5) or no IDE make it FAIL
if (Start-Case '7i fails with mcuxpresso of another build') {
    Invoke-McuxBuild @{} @('--stop-after', '6')
    $first = $Rc
    [System.IO.File]::Delete((Join-Path $Dir ('nxp\MCUXpressoIDE_9.9.99\ide\plugins\' +
                                              'com.nxp.mcuxpresso.ide_9.9.0.202601010000.jar')))
    New-McuxInstall (Join-Path $Dir 'nxp\MCUXpressoIDE_9.9.99') '9.9 [Build 98]'
    Invoke-McuxBuild
    $other = $Rc -eq 5 -and
             (Test-Output "[7] (i) FAIL: MCUXpresso IDE 9.9.98 in $Dir\nxp\MCUXpressoIDE_9.9.99, pinned is 9.9.99")
    [System.IO.File]::Delete((Join-Path $Dir 'nxp\MCUXpressoIDE_9.9.99\ide\mcuxpressoidec.exe'))
    Invoke-McuxBuild
    if ($first -eq 0 -and $other -and $Rc -eq 5 -and
        (Test-Output "[7] (i) FAIL: no MCUXpresso IDE in $Dir\nxp\MCUXpressoIDE_9.9.99\ide\mcuxpressoidec.exe") -and
        (Test-Output '[7] (j) FAIL: no MCUXpresso IDE in ') -and
        (Test-FileLine (Join-Path $Dir 'setup-report.txt') '  7j  FAIL')) {
        Write-Pass
    } else {
        Write-Fail "rc $first and $Rc"
    }
}

if (Start-Case 'mcuxpresso build marks an own .cproject change') {
    Invoke-McuxBuild @{} @('--stop-after', '6')
    $own = Join-Path (Get-LibDir) 'sblib\.cproject'
    [System.IO.File]::AppendAllText($own, "<!-- my change -->`n")
    Invoke-McuxBuild @{ SB_TEST_MCUX_REWRITE = '1' }
    if ($Rc -eq 5 -and [System.IO.File]::ReadAllText($own).Contains('<!-- my change -->') -and
        (Test-Output ('[7] (j)   lib:   M sblib/.cproject (changed before the build; the IDE may have rewritten it ' +
                      'too, check before you commit)')) -and
        (Test-Output '[7] reset the build change of logging/.cproject')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'report without rp and debug names no flash task') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--no-rp', '--no-debug') + $custom) $BuildEnv
    $report = Join-Path $Dir 'setup-report.txt'
    if ($Rc -eq 0 -and (Test-FileLine $report '  7i  PASS') -and
        (Test-FileLine $report '  RP2350 flash and debug: not set up (--no-rp)') -and
        -not (Test-Output 'Flash:')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Each check of 7i fails on its own: the stubs or the files of an earlier run (steps 0-6) are changed before step 7
foreach ($check in @(
        @('vscode of another commit', 'vscode', @{ SB_TEST_VSCODE_COMMIT = ('f' * 40) },
          "(i) FAIL: VS Code 1.99.0, commit $('f' * 40), pinned are 1.99.0 and $FixVscodeCommit"),
        @('vscode without an extension', 'vscode', @{}, '(i) FAIL: extension test.main@2.0.0 is not installed'),
        @('vscode that does not start', 'vscode', @{}, '(i) FAIL: VS Code in '),
        @('workspace file that is no json', 'vscode', @{}, '(i) FAIL: not valid JSON: '),
        @('workspace file missing', 'vscode', @{}, 'launch.json missing'),
        @('compile_commands.json missing', 'vscode', @{ SB_TEST_NO_COMPILE_COMMANDS = '1' },
          'compile_commands.json missing, the code completion of VS Code needs it'),
        @('clion that does not start', 'clion', @{ SB_TEST_CLION_RC = '1' }, '(i) FAIL: CLion in '),
        @('clion of another version', 'clion', @{ SB_TEST_CLION_VERSION = '9.9.8' },
          '(i) FAIL: CLion 9.9.8, pinned is CLion 9.9.9'),
        @('clion without a version line', 'clion', @{ SB_TEST_CLION_NOLINE = '1'; SB_TEST_CLION_NOISE = '1' },
          'does not start with --version (exit code 0, 3 lines without a version line), see setup.log'),
        @('clion that does not return', 'clion', @{ SB_TEST_CLION_SLEEP = '60'; SB_SETUP_FAKE_CLION_TIMEOUT = '3' },
          'hit the time limit of 3 s with --version, see setup.log'))) {
    if (Start-Case "7i fails with $($check[0])") {
        $custom = Get-CustomArgs $check[1]
        Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) $BuildEnv
        $code = Join-Path $Dir 'tools\vscode-1.99.0'
        switch ($check[0]) {
            'vscode without an extension' {
                [System.IO.File]::WriteAllText((Join-Path $code 'data\extensions.txt'), "test.dep@1.0.0`r`n")
            }
            'vscode that does not start' { Remove-Item -LiteralPath (Join-Path $code 'bin\code.cmd') }
            'workspace file that is no json' {
                [System.IO.File]::WriteAllText((Join-Path $Dir 'workspace\.vscode\tasks.json'), "{`"tasks`": [`n")
            }
            'workspace file missing' { Remove-Item -LiteralPath (Join-Path $Dir 'workspace\.vscode\launch.json') }
        }
        Invoke-Setup @('--yes') ($BuildEnv + $check[2])
        if ($Rc -eq 5 -and (Test-Output $check[3]) -and
            (Test-FileLine (Join-Path $Dir 'setup-report.txt') '  7i  FAIL') -and
            -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=7')) {
            Write-Pass
        } else {
            Write-Fail "rc $Rc"
        }
    }
}

if (Start-Case 'report names keys missing in an existing settings.json') {
    $custom = Get-CustomArgs 'vscode'
    Invoke-Setup (@('--yes', '--stop-after', '5') + $custom) $BuildEnv
    $settings = Join-Path $Dir 'tools\vscode-1.99.0\data\user-data\User\settings.json'
    [System.IO.File]::WriteAllText($settings, "{}`n")
    Invoke-Setup (@('--yes', '--restart') + $custom) $BuildEnv
    if ($Rc -eq 0 -and (Test-FileLine (Join-Path $Dir 'setup-report.txt') (
            "  Settings:   $settings existed before the setup and lacks update.mode, extensions.autoUpdate, " +
            'extensions.autoCheckUpdates, extensions.ignoreRecommendations, telemetry.telemetryLevel, ' +
            'cmake.enableAutomaticKitScan, C_Cpp.intelliSenseCachePath, C_Cpp.default.browse.databaseFilename, ' +
            'chat.disableAIFeatures;'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

foreach ($plan in @(@('vscode', ('[7] plan: (i) code --version, the pinned extensions of VS Code and the files in ' +
                                  'workspace\')),
                    @('clion', '[7] plan: (i) clion.bat --version and the files in workspace\'), @('none', ''))) {
    if (Start-Case "dry run plans the ide check of $($plan[0])") {
        Invoke-Setup @('--yes', '--dry-run', '--ide', $plan[0])
        if ($Rc -eq 0 -and (($plan[1] -eq '' -and -not (Test-Output 'plan: (i)')) -or
                            ($plan[1] -ne '' -and (Test-Output $plan[1])))) {
            Write-Pass
        } else {
            Write-Fail "rc $Rc"
        }
    }
}

# selfbus-env.ps1 and selfbus-env.cmd of the run before: ARM_TOOLCHAIN_PATH with /, the tools first in PATH
if (Start-Case 'environment files set the tools') {
    if (-not (Test-Path variable:BuiltDir)) {
        Write-Fail 'needs the test build check with stubs'
    } else {
        $arm = "$BuiltDir\tools\arm-gnu-toolchain-14.2.rel1".Replace('\', '/')
        $load = (". '$($BuiltDir.Replace("'", "''"))\selfbus-env.ps1'; `$env:ARM_TOOLCHAIN_PATH; `$env:PATH; " +
                 '$env:PICO_SDK_PATH; $env:PICOTOOL_DIR')
        $ps = & $Pwsh -NoProfile -Command $load
        $psi = [System.Diagnostics.ProcessStartInfo]::new($env:ComSpec)
        $psi.Arguments = ('/d /s /c "call "' + "$BuiltDir\selfbus-env.cmd" +
                          '" && set ARM_TOOLCHAIN_PATH && set PICO_SDK_PATH && set PICOTOOL_DIR"')
        $psi.UseShellExecute = $false
        $psi.RedirectStandardOutput = $true
        $process = [System.Diagnostics.Process]::Start($psi)
        $cmdOut = @($process.StandardOutput.ReadToEnd().Trim() -split "`r?`n")
        $process.WaitForExit()
        $paths = $ps[1] -split ';'
        if ($ps[0] -eq $arm -and $paths[0] -eq "$BuiltDir\tools\ninja-1.12.1" -and
            $paths[1] -eq "$BuiltDir\tools\arm-gnu-toolchain-14.2.rel1\bin" -and
            $paths[2] -eq "$BuiltDir\tools\picotool-2.2.0\picotool" -and
            $ps[2] -eq "$BuiltDir\tools\pico-sdk-2.2.0".Replace('\', '/') -and
            $ps[3] -eq "$BuiltDir\tools\picotool-2.2.0\picotool".Replace('\', '/') -and
            $cmdOut[0].EndsWith('/tools/arm-gnu-toolchain-14.2.rel1') -and
            $cmdOut[0].StartsWith('ARM_TOOLCHAIN_PATH=') -and
            $cmdOut[1].StartsWith('PICO_SDK_PATH=') -and $cmdOut[1].EndsWith('/tools/pico-sdk-2.2.0') -and
            $cmdOut[2].StartsWith('PICOTOOL_DIR=') -and $cmdOut[2].EndsWith('/tools/picotool-2.2.0/picotool')) {
            Write-Pass
        } else {
            Write-Fail "ps: $($ps -join ' | ') | cmd: $($cmdOut -join ' | ')"
        }
    }
}

# The apps find the library next to them through SB_PATH_TO_SBLIB_REPO without the warning of the CMake fallback; the
# report names the layout
if (Start-Case 'environment files and the report name the library next to the apps') {
    if (-not (Test-Path variable:BuiltDir)) {
        Write-Fail 'needs the test build check with stubs'
    } else {
        $lib = "$BuiltDir\repos\software-arm-lib"
        $ps = & $Pwsh -NoProfile -Command (". '$($BuiltDir.Replace("'", "''"))\selfbus-env.ps1'; " +
                                           '$env:SB_PATH_TO_SBLIB_REPO')
        $psi = [System.Diagnostics.ProcessStartInfo]::new($env:ComSpec)
        $psi.Arguments = ('/d /s /c "call "' + "$BuiltDir\selfbus-env.cmd" + '" && set SB_PATH_TO_SBLIB_REPO"')
        $psi.UseShellExecute = $false
        $psi.RedirectStandardOutput = $true
        $process = [System.Diagnostics.Process]::Start($psi)
        $cmdOut = $process.StandardOutput.ReadToEnd().Trim()
        $process.WaitForExit()
        if ($ps -ceq $lib.Replace('\', '/') -and $cmdOut -ceq "SB_PATH_TO_SBLIB_REPO=$($lib.Replace('\', '/'))" -and
            (Test-FileLine (Join-Path $BuiltDir 'setup-report.txt') (
                "Layout:  library $lib next to the apps $BuiltDir\repos\software-arm-incubation"))) {
            Write-Pass
        } else {
            Write-Fail "ps: $ps | cmd: $cmdOut"
        }
    }
}

if (Start-Case 'run again names the steps of the earlier run') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes') + $custom) $BuildEnv
    Invoke-Setup @('--yes') $BuildEnv
    if ($Rc -eq 0 -and (Test-Output '[7] done in an earlier run') -and
        (Test-Output ('setup finished: all checks PASS (steps 0-7 from an earlier run, not checked again; run ' +
                      'with --restart to check them again)'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'build check fails') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes') + $custom) ($BuildEnv + @{ SB_TEST_CMAKE_RC = '1' })
    $report = Join-Path $Dir 'setup-report.txt'
    if ($Rc -eq 5 -and (Test-Output '(a) FAIL: build-lpc.cmake failed, see setup.log') -and
        (Test-Output '(b) FAIL: out8-bcu1 build failed') -and (Test-FileLine $report '  7   FAIL') -and
        -not (Test-FileLine (Join-Path $Dir 'setup-state.txt') 'done=7')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'host tests skip without a host compiler') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--with-host-tests') + $custom) $BuildEnv
    if ($Rc -eq 0 -and (Test-FileLine (Join-Path $Dir 'setup-report.txt') `
                            '  7c  SKIP (no host compiler g++, clang++ or cl in PATH)')) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

# Starter: pwsh from the folder, from PATH or downloaded with its SHA-256; the exit code of the script. With a
# running pwsh older than 7.6 the starter would download its own, the tests that need one from PATH are skipped.
$OldPwsh = ''
if ($PSVersionTable.PSVersion -lt [version]'7.6') {
    $OldPwsh = "the running pwsh $($PSVersionTable.PSVersion) is older than 7.6, the starter does not take it"
}

if (Start-Case 'starter takes pwsh from PATH') {
    if ($OldPwsh -ne '') {
        Write-Skip $OldPwsh
    } else {
        Invoke-Starter '--help'
        if ($Rc -eq 0 -and (Test-Output 'PowerShell 7 from PATH') -and (Test-Output 'Usage: selfbus-setup.cmd') -and
            -not (Test-WhereOutput) -and -not (Test-Path -LiteralPath (Join-Path $Dir 'tools'))) {
            Write-Pass
        } else {
            Write-Fail "rc $Rc"
        }
    }
}

if (Start-Case 'starter passes the exit code') {
    if ($OldPwsh -ne '') {
        Write-Skip $OldPwsh
    } else {
        Invoke-Starter '--nonsense'
        Assert-Expect 2 'unknown option --nonsense'
    }
}

if (Start-Case 'starter without the script') {
    Move-Item -LiteralPath (Join-Path $Dir 'selfbus-setup.ps1') -Destination (Join-Path $Dir 'selfbus-setup.off')
    Invoke-Starter '--help'
    Assert-Expect 2 'selfbus-setup.ps1 is missing'
}

if (Start-Case 'starter wrong hash stops before extracting') {
    New-PwshFixture
    Invoke-Starter '--help' @{
        SB_SETUP_FAKE_PWSH_IN_PATH = 'none'; SB_SETUP_FAKE_PWSH_BASE_URL = (Get-FileUrl $FixPwsh)
    }
    $hash = Get-Sha256 "$FixPwsh\PowerShell-7.6.11-win-x64.zip"
    if ($Rc -eq 2 -and (Test-Output "SHA-256 of PowerShell-7.6.11-win-x64.zip is $hash") -and
        (Test-Output 'Nothing extracted.') -and -not (Test-Path -LiteralPath (Join-Path $Dir 'tools')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\PowerShell-7.6.11-win-x64.zip')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'downloads\PowerShell-7.6.11-win-x64.zip.part'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'starter download that hangs stops') {
    $server = Start-HangingServer
    $base = "https://127.0.0.1:$($server.LocalEndpoint.Port)"
    $file = 'PowerShell-7.6.11-win-x64.zip'
    $part = Join-Path $Dir "downloads\$file.part"
    New-TextFile $part 'left by an earlier run'
    $watch = [System.Diagnostics.Stopwatch]::StartNew()
    Invoke-Starter '--help' @{
        SB_SETUP_FAKE_PWSH_IN_PATH = 'none'; SB_SETUP_FAKE_PWSH_BASE_URL = $base
        SB_SETUP_FAKE_DOWNLOAD_TIMEOUT = [string]$HangTimeout
    }
    $watch.Stop()
    $server.Stop()
    if ((Test-HangingDownload "$base/$file" $part $watch) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc after $([int]$watch.Elapsed.TotalSeconds) s"
    }
}

if (Start-Case 'starter downloads pwsh with its hash') {
    New-PwshFixture
    Set-StarterHash (Get-Sha256 "$FixPwsh\PowerShell-7.6.11-win-x64.zip")
    $extra = @{ SB_SETUP_FAKE_PWSH_IN_PATH = 'none'; SB_SETUP_FAKE_PWSH_BASE_URL = (Get-FileUrl $FixPwsh) }
    Invoke-Starter '--nonsense' $extra
    $first = $Rc
    $firstOutput = $Output
    Invoke-Starter '--help' $extra
    if ($first -eq 2 -and $firstOutput.Contains('downloading file:///') -and
        $firstOutput.Contains('unknown option --nonsense') -and
        (Test-Path -LiteralPath (Join-Path $Dir 'tools\pwsh-7.6.11\pwsh.exe')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\.pwsh-7.6.11.part')) -and
        $Rc -eq 0 -and (Test-Output 'PowerShell 7.6.11 from tools\pwsh-7.6.11') -and -not (Test-Output 'downloading')) {
        Write-Pass
    } else {
        Write-Fail "rc $first, then $Rc"
    }
}

if (Start-Case 'starter downloads pwsh in a folder with ( ) &') {
    New-PwshFixture
    Set-StarterHash (Get-Sha256 "$FixPwsh\PowerShell-7.6.11-win-x64.zip")
    Invoke-Starter '--help' @{
        SB_SETUP_FAKE_PWSH_IN_PATH = 'none'; SB_SETUP_FAKE_PWSH_BASE_URL = (Get-FileUrl $FixPwsh)
    }
    if ($Rc -eq 0 -and (Test-Output 'Usage: selfbus-setup.cmd') -and
        (Test-Path -LiteralPath (Join-Path $Dir 'tools\pwsh-7.6.11\pwsh.exe'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'starter without pwsh in PATH and without hooks') {
    New-PwshFixture
    Set-StarterHash (Get-Sha256 "$FixPwsh\PowerShell-7.6.11-win-x64.zip")
    # Only the download comes from the fixture; PATH has no folder with a pwsh
    $path = @($BaseEnv.PATH -split ';' | Where-Object {
        $_ -ne '' -and -not (Test-Path -LiteralPath (Join-Path $_ 'pwsh.exe')) -and
        -not (Test-Path -LiteralPath (Join-Path $_ 'pwsh.cmd'))
    }) -join ';'
    Invoke-Starter '--help' @{ PATH = $path; SB_SETUP_FAKE_PWSH_BASE_URL = (Get-FileUrl $FixPwsh) }
    if ($Rc -eq 0 -and (Test-Output 'downloading file:///') -and (Test-Output 'Usage: selfbus-setup.cmd') -and
        -not (Test-WhereOutput)) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'starter replaces a folder without pwsh.exe') {
    New-PwshFixture
    Set-StarterHash (Get-Sha256 "$FixPwsh\PowerShell-7.6.11-win-x64.zip")
    New-TextFile (Join-Path $Dir 'tools\pwsh-7.6.11\left.txt') 'left from an earlier run'
    Invoke-Starter '--help' @{
        SB_SETUP_FAKE_PWSH_IN_PATH = 'none'; SB_SETUP_FAKE_PWSH_BASE_URL = (Get-FileUrl $FixPwsh)
    }
    if ($Rc -eq 0 -and (Test-Output 'Usage: selfbus-setup.cmd') -and
        (Test-Path -LiteralPath (Join-Path $Dir 'tools\pwsh-7.6.11\pwsh.exe')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\pwsh-7.6.11\left.txt')) -and
        -not (Test-Path -LiteralPath (Join-Path $Dir 'tools\pwsh-7.6.11\.pwsh-7.6.11.part'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'starter replaces a pwsh in PATH older than 7.6') {
    New-PwshFixture
    Set-StarterHash (Get-Sha256 "$FixPwsh\PowerShell-7.6.11-win-x64.zip")
    # A pwsh 7.5.4: the running pwsh, in whose command the version of PowerShell is replaced
    $old = Join-Path $Work 'old pwsh'
    $Created.Add($old)
    New-TextFile "$old\pwsh.cmd" ("@echo off`r`nset `"SB_ARGS=%*`"`r`n" +
                                  "set `"SB_ARGS=%SB_ARGS:`$PSVersionTable.PSVersion=[version]'7.5.4'%`"`r`n" +
                                  "`"$Pwsh`" %SB_ARGS%`r`n")
    Invoke-Starter '--help' @{ PATH = "$old;$($BaseEnv.PATH)"; SB_SETUP_FAKE_PWSH_BASE_URL = (Get-FileUrl $FixPwsh) }
    if ($Rc -eq 0 -and (Test-Output 'is older than PowerShell 7.6') -and (Test-Output 'downloading file:///') -and
        (Test-Output 'Usage: selfbus-setup.cmd') -and
        (Test-Path -LiteralPath (Join-Path $Dir 'tools\pwsh-7.6.11\pwsh.exe'))) {
        Write-Pass
    } else {
        Write-Fail "rc $Rc"
    }
}

if (Start-Case 'starter in a dry run') {
    $custom = Get-CustomArgs
    if ($OldPwsh -ne '') {
        Write-Skip $OldPwsh
    } else {
        Invoke-Starter ('--yes --dry-run --profile custom --lib-url "' + $FixLib + '" --lib-branch work --apps-url "' +
                        $FixApps + '" --apps-branch work')
        if ($Rc -eq 0 -and (Test-Output 'dry run finished') -and (Get-FilesInDir) -eq 'setup.log' -and
            (Test-Log "lib:  $FixLib (work)")) {
            Write-Pass
        } else {
            Write-Fail "rc $Rc, files: $(Get-FilesInDir)"
        }
    }
}

# Runs <file> <arguments> in a new console window, as Windows starts a program from Explorer; nothing is redirected.
# The window is minimized (visible, but not in the way) or as <style> says. <extra> are environment variables for it
# ($null removes one); output only in setup.log, exit code in Rc. Returns false if it did not end within <seconds> (it
# is ended then).
function Invoke-NewConsole([string]$File, [string]$Arguments, [hashtable]$Extra = @{}, [int]$Seconds = 120,
                           [string]$Style = 'Minimized') {
    $process = Start-NewConsole $File $Arguments $Extra $Style
    if (-not $process.WaitForExit($Seconds * 1000)) {
        $process.Kill($true)
        $script:Rc = -1
        return $false
    }
    $script:Rc = $process.ExitCode
    return $true
}

# Starts <file> <arguments> as Invoke-NewConsole and returns the process at once
function Start-NewConsole([string]$File, [string]$Arguments, [hashtable]$Extra, [string]$Style = 'Minimized') {
    $saved = @{}
    foreach ($key in $Extra.Keys) {
        $saved[$key] = [Environment]::GetEnvironmentVariable($key)
        [Environment]::SetEnvironmentVariable($key, $Extra[$key])
    }
    try {
        $psi = [System.Diagnostics.ProcessStartInfo]::new($File, $Arguments)
        $psi.UseShellExecute = $true
        $psi.WindowStyle = [System.Diagnostics.ProcessWindowStyle]$Style
        $psi.WorkingDirectory = $script:Dir
        $process = [System.Diagnostics.Process]::Start($psi)
    } finally {
        foreach ($key in $saved.Keys) {
            [Environment]::SetEnvironmentVariable($key, $saved[$key])
        }
    }
    return $process
}

# Environment of a starter in a new console: the running pwsh in PATH, no key is read at the end
$ConsoleEnv = @{
    PATH = "$(Split-Path -Parent $Pwsh);$env:PATH"; SB_SETUP_FAKE_KEY = '1'; SB_SETUP_FAKE_PWSH_IN_PATH = $null
}

# A double click: Explorer runs cmd.exe /c with the starter in a console of its own; the window stays open at the end,
# also after an error. --resume without an earlier run stops at once with exit code 2.
if (Start-Case 'double click keeps the window open') {
    if ($OldPwsh -ne '') {
        Write-Skip $OldPwsh
    } else {
        $setupCmd = Join-Path $Dir 'selfbus-setup.cmd'
        $ended = Invoke-NewConsole $env:ComSpec ('/c ""' + $setupCmd + '" --resume"') $ConsoleEnv
        if ($ended -and $Rc -eq 2 -and (Test-Log 'ERROR: --resume: there is no earlier run') -and
            (Test-Log 'Press any key to close this window') -and (Test-Log 'no key read (test hook)')) {
            Write-Pass
        } else {
            Write-Fail "ended $ended, rc $Rc"
        }
    }
}

# Nobody may have to press a key in a run without a person: a double click with --yes (also when it stops before the
# options are read) and a start in a hidden window end at once, without the test hook. Each run has a time limit.
$NoKeyEnv = $ConsoleEnv.Clone()
$NoKeyEnv.SB_SETUP_FAKE_KEY = $null
if (Start-Case 'double click with yes does not wait') {
    if ($OldPwsh -ne '') {
        Write-Skip $OldPwsh
    } else {
        $setupCmd = Join-Path $Dir 'selfbus-setup.cmd'
        $first = Invoke-NewConsole $env:ComSpec ('/c ""' + $setupCmd + '" --yes --resume"') $NoKeyEnv 60
        $firstRc = $Rc
        $log = [System.IO.File]::ReadAllText((Join-Path $Dir 'setup.log'))
        $ended = Invoke-NewConsole $env:ComSpec ('/c ""' + $setupCmd + '" --no-such-option --yes"') $NoKeyEnv 60
        if ($first -and $firstRc -eq 2 -and $log.Contains('ERROR: --resume: there is no earlier run') -and
            -not $log.Contains('Press any key') -and $ended -and $Rc -eq 2 -and
            (Test-Log 'ERROR: unknown option --no-such-option') -and -not (Test-Log 'Press any key')) {
            Write-Pass
        } else {
            Write-Fail "ended $first and $ended, rc $firstRc and $Rc"
        }
    }
}

if (Start-Case 'start in a hidden window does not wait') {
    if ($OldPwsh -ne '') {
        Write-Skip $OldPwsh
    } else {
        $setupCmd = Join-Path $Dir 'selfbus-setup.cmd'
        $ended = Invoke-NewConsole $env:ComSpec ('/c ""' + $setupCmd + '" --resume"') $NoKeyEnv 60 'Hidden'
        if ($ended -and $Rc -eq 2 -and (Test-Log 'ERROR: --resume: there is no earlier run') -and
            -not (Test-Log 'Press any key')) {
            Write-Pass
        } else {
            Write-Fail "ended $ended, rc $Rc"
        }
    }
}

# From a console that was open before (here PowerShell, which runs the starter with cmd.exe /c) nothing waits
if (Start-Case 'starter in an open console does not wait') {
    if ($OldPwsh -ne '') {
        Write-Skip $OldPwsh
    } else {
        $command = "& '$((Join-Path $Dir 'selfbus-setup.cmd').Replace("'", "''"))' --resume; exit `$LASTEXITCODE"
        $ended = Invoke-NewConsole $Pwsh "-NoProfile -Command `"$command`"" $ConsoleEnv
        if ($ended -and $Rc -eq 2 -and (Test-Log 'ERROR: --resume: there is no earlier run') -and
            -not (Test-Log 'Press any key')) {
            Write-Pass
        } else {
            Write-Fail "ended $ended, rc $Rc"
        }
    }
}

# Ctrl+C: a program that Ctrl+C ended returns STATUS_CONTROL_C_EXIT (0xC000013A); the setup ends with 130 as on Linux,
# notes the step, and --resume continues at that step
$CtrlCExit = '-1073741510'
if (Start-Case 'ctrl+c of a child ends the setup with 130') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) $BuildEnv
    $before = $Rc
    $interrupt = $BuildEnv.Clone()
    $interrupt.SB_TEST_CMAKE_RC = $CtrlCExit
    Invoke-Setup @('--yes') $interrupt
    $state = Join-Path $Dir 'setup-state.txt'
    $stopped = $Rc -eq 130 -and
               (Test-Output '[7] interrupted in step 7 (Ctrl+C); start the script again to continue (--resume)') -and
               (Test-Log '[7] interrupted in step 7 (Ctrl+C)') -and -not (Test-Output '(a) FAIL') -and
               (Test-FileLine $state 'done=6') -and -not (Test-FileLine $state 'done=7')
    $first = $Rc
    Invoke-Setup @('--yes', '--resume') $BuildEnv
    if ($before -eq 0 -and $stopped -and $Rc -eq 0 -and
        (Test-Output 'continuing an earlier run, done steps: 0 1 2 3 4 5 6') -and (Test-Output '[7] (a) PASS') -and
        (Test-FileLine $state 'done=7')) {
        Write-Pass
    } else {
        Write-Fail "rc $before, $first and $Rc"
    }
}

# A real Ctrl+C in the console of the setup (GenerateConsoleCtrlEvent, as the keyboard sends it) while the stub cmake
# waits in ping.exe: the setup ends with 130, the step is in setup.log, the state is the one before the step, and no
# child process is left
$CtrlCSender = Join-Path $Stubs 'send-ctrl-c.ps1'
[System.IO.File]::WriteAllLines($CtrlCSender, [string[]]@(
    'param([int]$Target)'
    'Add-Type -Namespace SbTest -Name Ctrl -MemberDefinition (@('
    '    "[DllImport(""kernel32.dll"")] public static extern bool FreeConsole();"'
    '    "[DllImport(""kernel32.dll"")] public static extern bool AttachConsole(uint p);"'
    '    "[DllImport(""kernel32.dll"")] public static extern bool SetConsoleCtrlHandler(System.IntPtr h, bool a);"'
    '    "[DllImport(""kernel32.dll"")] public static extern bool GenerateConsoleCtrlEvent(uint e, uint g);"'
    ') -join " ")'
    '$null = [SbTest.Ctrl]::FreeConsole()'
    'if (-not [SbTest.Ctrl]::AttachConsole($Target)) { exit 3 }'
    '$null = [SbTest.Ctrl]::SetConsoleCtrlHandler([System.IntPtr]::Zero, $true)'
    'if (-not [SbTest.Ctrl]::GenerateConsoleCtrlEvent(0, 0)) { exit 4 }'
    'exit 0'
))
# Runs the setup script <script> with the other arguments, Ctrl+C switched on first: a process may inherit the flag
# that ignores it (from a parent in a new process group), the setup would then not get the Ctrl+C of the test
$CtrlCOn = Join-Path $Stubs 'with-ctrl-c.ps1'
[System.IO.File]::WriteAllLines($CtrlCOn, [string[]]@(
    'param([string]$Script)'
    'Add-Type -Namespace SbTest -Name CtrlOn -MemberDefinition (' +
    '"[DllImport(""kernel32.dll"")] public static extern bool SetConsoleCtrlHandler(System.IntPtr h, bool a);")'
    '$null = [SbTest.CtrlOn]::SetConsoleCtrlHandler([System.IntPtr]::Zero, $false)'
    '& $Script @args'
    'exit $LASTEXITCODE'
))

# Processes of ping.exe with <count> as its -n, without those of an earlier test (PingBefore)
$PingBefore = @()
function Get-PingProcesses([string]$Count) {
    return @(Get-CimInstance -ClassName Win32_Process -Filter "Name = 'PING.EXE'" |
             Where-Object { "$($_.CommandLine)".Contains("-n $Count 127.0.0.1") -and
                            $_.ProcessId -notin $script:PingBefore })
}

if (Start-Case 'ctrl+c ends the setup and its child processes') {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) $BuildEnv
    $before = $Rc
    $extra = @{}
    foreach ($table in @($BaseEnv, $BuildEnv)) {
        foreach ($key in $table.Keys) {
            $extra[$key] = $table[$key]
        }
    }
    $extra.SB_TEST_LOG = "$Dir.cmake.log"
    $extra.SB_TEST_CMAKE_SLEEP = '97'
    $extra.SB_SETUP_FAKE_KEY = '1'
    $PingBefore = @(Get-PingProcesses '97' | ForEach-Object { $_.ProcessId })
    $command = '-NoProfile -File "' + $CtrlCOn + '" "' + (Join-Path $Dir 'selfbus-setup.ps1') + '" --yes'
    $process = Start-NewConsole $Pwsh $command $extra 'Hidden'
    $watch = [System.Diagnostics.Stopwatch]::StartNew()
    while (@(Get-PingProcesses '97').Count -eq 0 -and -not $process.HasExited -and $watch.Elapsed.TotalSeconds -lt 60) {
        [System.Threading.Thread]::Sleep(300)
    }
    $sent = -1
    if (-not $process.HasExited) {
        & $Pwsh -NoProfile -File $CtrlCSender $process.Id
        $sent = $LASTEXITCODE
    }
    if (-not $process.WaitForExit(30000)) {
        $process.Kill($true)
    }
    $Rc = $process.ExitCode
    $watch.Restart()
    while (@(Get-PingProcesses '97').Count -gt 0 -and $watch.Elapsed.TotalSeconds -lt 10) {
        [System.Threading.Thread]::Sleep(300)
    }
    $left = @(Get-PingProcesses '97').Count
    $state = Join-Path $Dir 'setup-state.txt'
    if ($before -eq 0 -and $sent -eq 0 -and $Rc -eq 130 -and $left -eq 0 -and
        (Test-Log '[7] interrupted in step 7 (Ctrl+C); start the script again to continue (--resume)') -and
        (Test-FileLine $state 'done=6') -and -not (Test-FileLine $state 'done=7') -and
        -not [System.IO.File]::ReadAllText("$Dir.cmake.log").Contains('slept')) {
        Write-Pass
    } else {
        Get-PingProcesses '97' | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
        Write-Fail "rc $before and $Rc, sent $sent, $left ping.exe left"
    }
}

# A child that ignores Ctrl+C (a program can switch it off for itself, SetConsoleCtrlHandler(NULL, TRUE)) does not end
# by it: the setup ends it after Ctrl+C. Here the stub cmake runs a pwsh that does so and waits for it, or starts it
# in the background and ends before the Ctrl+C (the pwsh then has no living parent, but holds the output open).
$Stubborn = Join-Path $Stubs 'noctrl.ps1'
[System.IO.File]::WriteAllLines($Stubborn, [string[]]@(
    'param([int]$Seconds)'
    'Add-Type -Namespace SbTest -Name NoCtrl -MemberDefinition (' +
    '"[DllImport(""kernel32.dll"")] public static extern bool SetConsoleCtrlHandler(System.IntPtr h, bool a);")'
    '$null = [SbTest.NoCtrl]::SetConsoleCtrlHandler([System.IntPtr]::Zero, $true)'
    'Start-Sleep -Seconds $Seconds'
))

# Processes of that pwsh with <seconds>
function Get-StubbornProcesses([string]$Seconds) {
    return @(Get-CimInstance -ClassName Win32_Process |
             Where-Object { "$($_.CommandLine)".Contains("noctrl.ps1"" $Seconds") })
}

# Runs the setup until step 7, where the stub cmake starts that pwsh for <seconds> as <variable> says, sends Ctrl+C
# and checks that the setup ended with 130, the pwsh is gone and setup.log names it. With <orphan> Ctrl+C comes after
# the stub cmake ended.
function Test-StubbornChild([string]$Variable, [string]$Seconds, [bool]$Orphan) {
    $custom = Get-CustomArgs
    Invoke-Setup (@('--yes', '--stop-after', '6') + $custom) $BuildEnv
    $before = $Rc
    $extra = @{}
    foreach ($table in @($BaseEnv, $BuildEnv)) {
        foreach ($key in $table.Keys) {
            $extra[$key] = $table[$key]
        }
    }
    $extra.SB_TEST_LOG = "$Dir.cmake.log"
    $extra[$Variable] = $Seconds
    $extra.SB_TEST_PWSH = $Pwsh
    $command = '-NoProfile -File "' + $CtrlCOn + '" "' + (Join-Path $Dir 'selfbus-setup.ps1') + '" --yes'
    $process = Start-NewConsole $Pwsh $command $extra 'Hidden'
    $watch = [System.Diagnostics.Stopwatch]::StartNew()
    while (@(Get-StubbornProcesses $Seconds).Count -eq 0 -and -not $process.HasExited -and
           $watch.Elapsed.TotalSeconds -lt 60) {
        [System.Threading.Thread]::Sleep(300)
    }
    # pwsh needs a moment after its start for SetConsoleCtrlHandler; the stub cmake ends 2 s after its start
    [System.Threading.Thread]::Sleep(4000)
    $parentLeft = @(Get-StubbornProcesses $Seconds | Where-Object {
        $null -ne (Get-Process -Id $_.ParentProcessId -ErrorAction SilentlyContinue) }).Count
    $sent = -1
    if (-not $process.HasExited) {
        & $Pwsh -NoProfile -File $CtrlCSender $process.Id
        $sent = $LASTEXITCODE
    }
    $ended = $process.WaitForExit(30000)
    if (-not $ended) {
        $process.Kill($true)
    }
    $script:Rc = $process.ExitCode
    $watch.Restart()
    while (@(Get-StubbornProcesses $Seconds).Count -gt 0 -and $watch.Elapsed.TotalSeconds -lt 10) {
        [System.Threading.Thread]::Sleep(300)
    }
    $left = @(Get-StubbornProcesses $Seconds).Count
    if ($before -eq 0 -and $sent -eq 0 -and $ended -and $Rc -eq 130 -and $left -eq 0 -and
        ($parentLeft -eq 0) -eq $Orphan -and (Test-Log 'ending the child process pwsh') -and
        (Test-Log '[7] interrupted in step 7 (Ctrl+C); start the script again to continue (--resume)') -and
        -not [System.IO.File]::ReadAllText("$Dir.cmake.log").Contains('ignored')) {
        Write-Pass
    } else {
        Get-StubbornProcesses $Seconds | ForEach-Object {
            Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue
        }
        Write-Fail "rc $before and $Rc, ended $ended, sent $sent, $left left, parent left $parentLeft"
    }
}

if (Start-Case 'ctrl+c ends a child that ignores it') {
    Test-StubbornChild 'SB_TEST_CMAKE_NOCTRL' '93' $false
}

if (Start-Case 'ctrl+c ends a child that ignores it after its parent ended') {
    Test-StubbornChild 'SB_TEST_CMAKE_ORPHAN' '91' $true
}

# The rule by which the watch notes child processes (SbSetup.Children.Accept, made-up processes; 1 is the setup).
# Noted: 10 (started at 0 s, its ID now belongs to a process started at 50 s), 20 (at 5 s, still running) and 40 (at
# 7 s, ended). Now: 30 (child of the new 10, at 60 s), 21 (child of 20, at 8 s), 22 (child of the ended 40, at 9 s).
# Only 1, 20 and 21 may be noted afterwards; with the old rule 10, 30 and 40 stayed noted as well.
if (Start-Case 'ctrl+c watch notes no child of a process whose ID is used again') {
    $result = 'not run'
    try {
        $tokens = $null
        $errors = $null
        $ast = [System.Management.Automation.Language.Parser]::ParseFile((Join-Path $Dir 'selfbus-setup.ps1'),
                                                                          [ref]$tokens, [ref]$errors)
        $assign = $ast.Find({
            param($node)
            $node -is [System.Management.Automation.Language.AssignmentStatementAst] -and
            "$($node.Left)" -eq '$SbChildrenCode'
        }, $false)
        if ($null -eq ('SbSetup.Children' -as [type])) {
            Add-Type -TypeDefinition $assign.Right.Expression.Value
        }
        $t0 = [datetime]::new(2026, 1, 1)
        $result = ([SbSetup.Children]::Accept(1, [int[]]@(1, 10, 20, 40),
            [datetime[]]@($t0, $t0, $t0.AddSeconds(5), $t0.AddSeconds(7)),
            [int[]]@(1, 10, 20, 30, 21, 22), [int[]]@(0, 4, 1, 10, 20, 40),
            [datetime[]]@($t0, $t0.AddSeconds(50), $t0.AddSeconds(5), $t0.AddSeconds(60), $t0.AddSeconds(8),
                          $t0.AddSeconds(9)))) -join ' '
    } catch {
        $result = "error: $_"
    }
    if ($result -eq '1 20 21') {
        Write-Pass
    } else {
        Write-Fail "noted: $result"
    }
}

# Removes the entry <entry> and what is in it. A link or junction is removed itself, never what it points to;
# read-only files (git objects of the fixtures) are made writable first.
function Remove-Entry([System.IO.FileSystemInfo]$Entry) {
    $isLink = ($Entry.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0
    if (-not $isLink -and $Entry -is [System.IO.DirectoryInfo]) {
        foreach ($child in $Entry.EnumerateFileSystemInfos()) {
            Remove-Entry $child
        }
    } elseif (-not $isLink -and ($Entry.Attributes -band [System.IO.FileAttributes]::ReadOnly) -ne 0) {
        $Entry.Attributes = $Entry.Attributes -bxor [System.IO.FileAttributes]::ReadOnly
    }
    $Entry.Delete()
}

# Removes <path> if it is there; a program of a test may still hold a file for a while, so it tries
# RemoveAttempts times a second apart and then writes a warning. Returns whether <path> is gone.
function Remove-Created([string]$Path) {
    for ($attempt = 1; $true; $attempt++) {
        try {
            if (Test-Path -LiteralPath $Path) {
                Remove-Entry (Get-Item -LiteralPath $Path -Force)
            }
            return $true
        } catch {
            if ($attempt -ge $RemoveAttempts) {
                [Console]::Out.WriteLine("warning: could not remove ${Path}: $($_.Exception.Message)")
                return $false
            }
            Start-Sleep -Seconds 1
        }
    }
}

# Clean up: only what the run created, and only after a run without a failed test and without -Keep
[Console]::Out.WriteLine('')
if ($Keep) {
    [Console]::Out.WriteLine("kept the work folder $Work (-Keep)")
} elseif ($Failed -gt 0) {
    foreach ($failedDir in $FailedDirs | Select-Object -Unique) {
        [Console]::Out.WriteLine("kept the failed test $failedDir")
    }
    [Console]::Out.WriteLine("kept the work folder $Work")
} else {
    $removed = $true
    foreach ($path in $Created | Select-Object -Unique) {
        $removed = (Remove-Created $path) -and $removed
    }
    if ($WorkCreated -and @(Get-ChildItem -LiteralPath $Work -Force).Count -eq 0) {
        $removed = (Remove-Created $Work) -and $removed
    }
    if ($WorkCreated -and (Test-Path -LiteralPath $Work)) {
        [Console]::Out.WriteLine("kept the work folder $Work (not empty)")
    } elseif ($removed) {
        [Console]::Out.WriteLine("removed what the tests created in $Work")
    }
}
[Console]::OutputEncoding = $SavedEncoding
[Console]::Out.WriteLine('')
[Console]::Out.WriteLine("$Passed passed, $Failed failed, $Skipped skipped")
if ($Failed -gt 0) {
    exit 1
}
exit 0
