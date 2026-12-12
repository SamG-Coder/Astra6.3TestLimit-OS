@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
title Astra OS - WSL
if not exist "start-astra.sh" (
    echo Extract the entire Astra ZIP to a writable folder first.
    goto fail
)
set "WSL=%SystemRoot%\System32\wsl.exe"
if exist "%SystemRoot%\Sysnative\wsl.exe" set "WSL=%SystemRoot%\Sysnative\wsl.exe"
if not exist "%WSL%" goto setup
set "MODE="
if /i "%~1"=="--headless" set "MODE=--headless"
rem WSL inherits and translates our working directory, even with spaces.
if defined ASTRA_WSL_DISTRO (
    "%WSL%" -d "%ASTRA_WSL_DISTRO%" --exec /bin/bash ./start-astra.sh %MODE%
) else (
    "%WSL%" --exec /bin/bash ./start-astra.sh %MODE%
)
if not "%ERRORLEVEL%"=="0" goto setup
popd
exit /b 0

:setup
echo.
echo Check the message above. To list WSL distributions, run wsl -l -v in PowerShell.
echo If WSL or Ubuntu is missing, run wsl --install -d Ubuntu as administrator.
echo Finish Ubuntu's first-time setup and then reopen this launcher.
:fail
popd
pause
exit /b 1
