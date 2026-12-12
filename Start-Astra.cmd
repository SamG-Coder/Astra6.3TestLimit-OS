@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
title Astra OS

rem The release ZIP already contains the disk. A source checkout ships the ZIP.
if exist "astra.img" goto disk
if not exist "dist\Astra-x86.zip" goto missing
echo Preparing the Astra disk from the local release...
"%SystemRoot%\System32\tar.exe" -xkf "dist\Astra-x86.zip" astra.img
if errorlevel 1 goto extract_failed

:disk
for %%F in ("astra.img") do if not "%%~zF"=="8388608" goto invalid
call :find_qemu
if defined EMU goto boot

set "WINGET="
for %%W in (winget.exe) do set "WINGET=%%~$PATH:W"
if not defined WINGET if exist "%LOCALAPPDATA%\Microsoft\WindowsApps\winget.exe" set "WINGET=%LOCALAPPDATA%\Microsoft\WindowsApps\winget.exe"
if not defined WINGET goto missing_winget

echo QEMU is missing. Installing QEMU for Windows with WinGet...
echo Allow the Windows installation prompt if it appears.
"%WINGET%" install --id SoftwareFreedomConservancy.QEMU --exact --source winget --silent
set "INSTALL_RESULT=%ERRORLEVEL%"
rem A fresh installation may not have updated this process's PATH.
call :find_qemu
if defined EMU goto boot
if not "%INSTALL_RESULT%"=="0" goto install_failed
echo WinGet finished but the QEMU system executable was not found.
echo Reopen this launcher after Windows updates PATH, or add the QEMU folder to PATH.
goto fail

:boot
echo Starting Astra with "%EMU%"
"%EMU%" -machine pc -cpu pentium3 -m 16 -vga std -nic none -drive file=astra.img,format=raw,if=ide,index=0 -boot c -serial none -monitor none
if not "%ERRORLEVEL%"=="0" goto boot_failed
popd
exit /b 0

:find_qemu
set "EMU="
for %%E in (qemu-system-i386.exe qemu-system-x86_64.exe) do (
    if not defined EMU if exist "%ProgramFiles%\qemu\%%E" set "EMU=%ProgramFiles%\qemu\%%E"
    if not defined EMU if defined ProgramW6432 if exist "%ProgramW6432%\qemu\%%E" set "EMU=%ProgramW6432%\qemu\%%E"
    if not defined EMU if exist "%LOCALAPPDATA%\Programs\qemu\%%E" set "EMU=%LOCALAPPDATA%\Programs\qemu\%%E"
    if not defined EMU if not "%%~$PATH:E"=="" set "EMU=%%~$PATH:E"
)
exit /b 0

:missing
echo Extract all files from Astra-x86.zip into a writable folder first.
goto fail
:extract_failed
echo Windows could not unpack the disk. Extract dist\Astra-x86.zip into a new folder and run the launcher there.
goto fail
:invalid
echo This astra.img has the wrong size. Keep a backup and extract the ZIP into a new folder.
goto fail
:missing_winget
echo WinGet is unavailable. Install or update App Installer from Microsoft Store, then retry.
echo You can also install QEMU separately and put its folder on PATH.
goto fail
:install_failed
echo QEMU installation did not complete. WinGet returned %INSTALL_RESULT%.
echo Check your connection and the WinGet message above, then run this launcher again.
goto fail
:boot_failed
echo QEMU exited with an error. Check that the disk is writable and no other VM is using it.
:fail
popd
pause
exit /b 1
