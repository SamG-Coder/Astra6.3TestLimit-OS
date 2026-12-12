@echo off
setlocal
pushd "%~dp0"
if not exist "astra.img" (
    echo Extract the entire ZIP before starting Astra.
    pause
    exit /b 1
)
set "EMU="
for %%E in (qemu-system-i386.exe qemu-system-x86_64.exe) do (
    if not defined EMU if exist "%ProgramFiles%\qemu\%%E" set "EMU=%ProgramFiles%\qemu\%%E"
    if not defined EMU for %%P in (%%E) do if not "%%~$PATH:P"=="" set "EMU=%%~$PATH:P"
)
if not defined EMU (
    echo QEMU for Windows is required. Install it in Program Files\qemu or add it to PATH.
    pause
    exit /b 1
)
"%EMU%" -machine pc -cpu pentium3 -m 16 -vga std -nic none -drive file=astra.img,format=raw,if=ide,index=0 -boot c -serial none -monitor none
if errorlevel 1 pause
popd
