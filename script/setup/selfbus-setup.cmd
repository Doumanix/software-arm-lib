@echo off
rem Starter of the Selfbus setup on Windows: runs selfbus-setup.ps1 of this folder with PowerShell 7, passes all
rem arguments to it and ends with its exit code.
rem
rem Put selfbus-setup.cmd and selfbus-setup.ps1 into an empty folder and start it there: selfbus-setup.cmd [options]
rem PowerShell 7.6 or newer is taken from tools\pwsh-<version>\ of this folder, then from PATH. Otherwise the pinned
rem portable ZIP is downloaded to downloads\ with curl.exe, checked with its SHA-256 (certutil) and extracted to
rem tools\pwsh-<version>\ with tar.exe. No administrator rights, no installation, nothing outside this folder.
rem The script runs with -ExecutionPolicy Bypass for this process only, the policy of the system is not changed.
rem Started by a double click, the window stays open at the end until a key is pressed (selfbus-setup.ps1 waits).
rem
rem The pin is a copy of PWSH_* in script/tool-pins.txt of the library: this file runs before the library is
rem cloned. Change both together; the tests check that they are equal.
rem
rem Test hooks (only for script/setup/test/, not for normal use):
rem   SB_SETUP_FAKE_PWSH_BASE_URL=<url>   download the ZIP from here (file:// works), the SHA-256 is checked anyway
rem   SB_SETUP_FAKE_PWSH_IN_PATH=none     take no pwsh from PATH
rem   SB_SETUP_FAKE_DOWNLOAD_TIMEOUT=<s>  seconds without download progress and for a connection attempt instead
rem                                       of 60 and 30

setlocal EnableExtensions DisableDelayedExpansion

set "SB_PWSH_VERSION=7.6.11"
set "SB_PWSH_BASE_URL=https://github.com/PowerShell/PowerShell/releases/download/v7.6.11"
set "SB_PWSH_FILE=PowerShell-7.6.11-win-x64.zip"
set "SB_PWSH_SHA256=6be9b24d7675e053209e4c7a388f01524d95c8eb083523b45ee40523d91a463a"

set "SB_ROOT=%~dp0"
set "SB_ROOT=%SB_ROOT:~0,-1%"
set "SB_SCRIPT=%SB_ROOT%\selfbus-setup.ps1"
set "SB_PWSH_DIR=%SB_ROOT%\tools\pwsh-%SB_PWSH_VERSION%"
set "SB_PWSH_PART=%SB_ROOT%\tools\.pwsh-%SB_PWSH_VERSION%.part"
set "SB_ZIP=%SB_ROOT%\downloads\%SB_PWSH_FILE%"
set "SB_SYS=%SystemRoot%\System32"
set "SB_PWSH="
set "SB_PATH_PWSH="

if exist "%SB_SCRIPT%" goto have_script
echo ERROR: selfbus-setup.ps1 is missing in "%SB_ROOT%", put it next to selfbus-setup.cmd
exit /b 2
:have_script

rem 1. PowerShell of an earlier run in this folder
if not exist "%SB_PWSH_DIR%\pwsh.exe" goto no_folder_pwsh
set "SB_PWSH=%SB_PWSH_DIR%\pwsh.exe"
echo PowerShell %SB_PWSH_VERSION% from tools\pwsh-%SB_PWSH_VERSION%
goto run
:no_folder_pwsh

rem 2. pwsh 7.6 or newer in PATH; "call" also runs a pwsh.cmd and comes back
if /i "%SB_SETUP_FAKE_PWSH_IN_PATH%"=="none" goto download
rem Programs of Windows with their full path: cmd looks in the current folder first. In for /f the outer quotes
rem are escaped with ^: so this cmd sees the inner pairs, keeps the path quoted and 2^>nul redirects
for /f "delims=" %%p in ('^""%SB_SYS%\where.exe" pwsh 2^>nul^"') do (
    if not defined SB_PATH_PWSH set "SB_PATH_PWSH=%%p"
)
if not defined SB_PATH_PWSH goto download
call "%SB_PATH_PWSH%" -NoLogo -NoProfile -NonInteractive ^
    -Command "if ($PSVersionTable.PSVersion -lt [version]'7.6') { exit 1 }" >nul 2>nul
if errorlevel 1 goto old_pwsh
set "SB_PWSH=%SB_PATH_PWSH%"
echo PowerShell 7 from PATH: "%SB_PATH_PWSH%"
goto run
:old_pwsh
echo "%SB_PATH_PWSH%" is older than PowerShell 7.6

rem 3. Download the pinned portable ZIP, check it and extract it
:download
set "SB_URL=%SB_PWSH_BASE_URL%/%SB_PWSH_FILE%"
set "SB_PROTO==https"
if defined SB_SETUP_FAKE_PWSH_BASE_URL set "SB_URL=%SB_SETUP_FAKE_PWSH_BASE_URL%/%SB_PWSH_FILE%"
if defined SB_SETUP_FAKE_PWSH_BASE_URL set "SB_PROTO==https,file"
for %%t in (curl.exe tar.exe certutil.exe) do if not exist "%SB_SYS%\%%t" (
    echo ERROR: %SB_SYS%\%%t is missing, it comes with Windows 10 1803 and later
    exit /b 2
)
echo PowerShell %SB_PWSH_VERSION% is set up in tools\pwsh-%SB_PWSH_VERSION%
if not exist "%SB_ROOT%\downloads" mkdir "%SB_ROOT%\downloads" || exit /b 2
if not exist "%SB_ZIP%" goto fetch
call :sha256 "%SB_ZIP%"
if /i "%SB_ACTUAL%"=="%SB_PWSH_SHA256%" (
    echo %SB_PWSH_FILE% already downloaded
    goto extract
)
del /f /q "%SB_ZIP%"
:fetch
rem Below 10 KB/s for 60 s or a connection attempt over 30 s ends as a timeout, which --retry repeats
set "SB_STALL=60"
set "SB_CONNECT=30"
if defined SB_SETUP_FAKE_DOWNLOAD_TIMEOUT set "SB_STALL=%SB_SETUP_FAKE_DOWNLOAD_TIMEOUT%"
if defined SB_SETUP_FAKE_DOWNLOAD_TIMEOUT set "SB_CONNECT=%SB_SETUP_FAKE_DOWNLOAD_TIMEOUT%"
echo downloading %SB_URL%
"%SB_SYS%\curl.exe" --proto "%SB_PROTO%" --proto-redir =https --fail --location --silent --show-error ^
    --speed-limit 10240 --speed-time %SB_STALL% --connect-timeout %SB_CONNECT% --retry 2 ^
    --output "%SB_ZIP%.part" -- "%SB_URL%"
if not errorlevel 1 goto check
if exist "%SB_ZIP%.part" del /f /q "%SB_ZIP%.part"
echo ERROR: download of %SB_URL% failed (the connection may be too slow or broken)
exit /b 2
:check
call :sha256 "%SB_ZIP%.part"
if /i "%SB_ACTUAL%"=="%SB_PWSH_SHA256%" goto hash_ok
del /f /q "%SB_ZIP%.part"
echo ERROR: SHA-256 of %SB_PWSH_FILE% is %SB_ACTUAL%, expected %SB_PWSH_SHA256%. Nothing extracted.
exit /b 2
:hash_ok
move /y "%SB_ZIP%.part" "%SB_ZIP%" >nul || exit /b 2
:extract
rem Extracted to a .part folder first, so that an interrupted run is not taken for PowerShell
if exist "%SB_PWSH_PART%" rmdir /s /q "%SB_PWSH_PART%"
mkdir "%SB_PWSH_PART%" || exit /b 2
echo extracting %SB_PWSH_FILE% to tools\pwsh-%SB_PWSH_VERSION%
"%SB_SYS%\tar.exe" -xf "%SB_ZIP%" -C "%SB_PWSH_PART%"
if errorlevel 1 goto bad_zip
if not exist "%SB_PWSH_PART%\pwsh.exe" goto bad_zip
rem A folder left there without pwsh.exe (an earlier run, a virus scanner) would take the .part folder in it
if exist "%SB_PWSH_DIR%" rmdir /s /q "%SB_PWSH_DIR%"
move "%SB_PWSH_PART%" "%SB_PWSH_DIR%" >nul || exit /b 2
if not exist "%SB_PWSH_DIR%\pwsh.exe" goto lost_pwsh
set "SB_PWSH=%SB_PWSH_DIR%\pwsh.exe"

:run
"%SB_PWSH%" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%SB_SCRIPT%" %*
exit /b %ERRORLEVEL%

:bad_zip
echo ERROR: extracting %SB_PWSH_FILE% failed or it contains no pwsh.exe
exit /b 2

:lost_pwsh
echo ERROR: tools\pwsh-%SB_PWSH_VERSION%\pwsh.exe is missing after extracting %SB_PWSH_FILE%
exit /b 2

rem SHA-256 of the file %1 in SB_ACTUAL (lower case by certutil, blanks of older versions removed)
:sha256
set "SB_ACTUAL="
for /f "skip=1 delims=" %%h in ('^""%SB_SYS%\certutil.exe" -hashfile "%~1" SHA256^"') do (
    if not defined SB_ACTUAL set "SB_ACTUAL=%%h"
)
if defined SB_ACTUAL set "SB_ACTUAL=%SB_ACTUAL: =%"
goto :eof
