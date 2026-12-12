@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
title Astra OS

rem In a source checkout, unpack the disk once. Never replace a user's disk.
if exist "astra.img" goto disk
if not exist "dist\Astra-x86.zip" goto missing
echo Preparing the Astra disk from the local release...
"%SystemRoot%\System32\tar.exe" -xkf "dist\Astra-x86.zip" astra.img
if errorlevel 1 goto extract_failed

:disk
for %%F in ("astra.img") do if not "%%~zF"=="8388608" goto invalid
rem Keep file paths in the environment. Do not interpolate them into commands.
set "ASTRA_ARG=%~1"
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -STA -Command ^
  "$ErrorActionPreference='Stop';" ^
  "$names=@('qemu-system-i386.exe','qemu-system-x86_64.exe','qemu-system-i386w.exe','qemu-system-x86_64w.exe');" ^
  "$cache=Join-Path $env:LOCALAPPDATA 'AstraOS\qemu.path';" ^
  "function Resolve-Emulator([string]$item) {" ^
  "  if (!$item) {return}; $item=$item.Trim().Trim([char]34);" ^
  "  if (!(Test-Path -LiteralPath $item -ErrorAction SilentlyContinue)) {return};" ^
  "  $entry=Get-Item -LiteralPath $item -ErrorAction SilentlyContinue;" ^
  "  if (!$entry.PSIsContainer) {if ($entry.Name -in $names) {return $entry.FullName}; return};" ^
  "  foreach ($base in @($entry.FullName,($entry.FullName+'\bin'))) {" ^
  "    foreach ($name in $names) { $file=Join-Path $base $name; if ([IO.File]::Exists($file)) {return $file} }" ^
  "  }" ^
  "};" ^
  "function Find-Emulator {" ^
  "  if ([IO.File]::Exists($cache)) { $found=Resolve-Emulator ([IO.File]::ReadAllText($cache)); if ($found) {return $found} };" ^
  "  $roots=@($env:ProgramW6432,$env:ProgramFiles,[Environment]::GetEnvironmentVariable('ProgramFiles(x86)'),($env:LOCALAPPDATA+'\Programs'),$env:LOCALAPPDATA,$env:SystemDrive);" ^
  "  foreach ($dir in $roots) { if ($dir) { $found=Resolve-Emulator ($dir+'\qemu'); if ($found) {return $found} } };" ^
  "  foreach ($n in $names) { $app=Get-Command $n -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1; if ($app) {return $app.Source} };" ^
  "  foreach ($scope in @('Machine','User')) {" ^
  "    foreach ($dir in ([Environment]::GetEnvironmentVariable('Path',$scope) -split ';')) {" ^
  "      if ($dir -match 'qemu') { $found=Resolve-Emulator $dir; if ($found) {return $found} }" ^
  "    }" ^
  "  };" ^
  "  foreach ($hive in @('HKLM:\SOFTWARE','HKCU:\SOFTWARE','HKLM:\SOFTWARE\WOW6432Node','HKCU:\SOFTWARE\WOW6432Node')) {" ^
  "    $win=$hive+'\Microsoft\Windows\CurrentVersion';" ^
  "    $keys=@(Get-ItemProperty -LiteralPath ($hive+'\QEMU') -ErrorAction SilentlyContinue);" ^
  "    $keys+=@(Get-ItemProperty -Path ($win+'\Uninstall\*') -ErrorAction SilentlyContinue | Where-Object { $_.DisplayName -match '^QEMU(\s|$)' });" ^
  "    foreach ($key in $keys) {" ^
  "      $script:registered=$true;" ^
  "      $folders=@($key.Install_Dir,$key.InstallDir,$key.InstallLocation,$key.'(default)');" ^
  "      foreach ($cmd in @($key.UninstallString,$key.DisplayIcon)) {" ^
  "        if ($cmd -match '([A-Za-z]:\\.+?\.exe)') { $folders+=[IO.Path]::GetDirectoryName($Matches[1]) }" ^
  "      };" ^
  "      foreach ($dir in $folders) { $found=Resolve-Emulator $dir; if ($found) {return $found} }" ^
  "    };" ^
  "    foreach ($n in $names) { $key=Get-ItemProperty -LiteralPath ($win+'\App Paths\'+$n) -ErrorAction SilentlyContinue; $found=Resolve-Emulator $key.'(default)'; if ($found) {return $found} }" ^
  "  };" ^
  "  $packages=Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages';" ^
  "  foreach ($pkg in (Get-ChildItem -LiteralPath $packages -Directory -Filter 'SoftwareFreedomConservancy.QEMU*' -ErrorAction SilentlyContinue)) {" ^
  "    foreach ($dir in @($pkg)+@(Get-ChildItem -LiteralPath $pkg.FullName -Directory -ErrorAction SilentlyContinue)) { $found=Resolve-Emulator $dir.FullName; if ($found) {return $found} }" ^
  "  }" ^
  "};" ^
  "$registered=$false; $exe=$null; $hint=$env:ASTRA_ARG; if (!$hint) { $hint=$env:ASTRA_QEMU };" ^
  "if ($hint -and $hint -ne '--browse') { $exe=Resolve-Emulator $hint };" ^
  "if (!$hint) {" ^
  "  $exe=Find-Emulator;" ^
  "  if (!$exe -and !$registered) {" ^
  "    $wg=Get-Command winget.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1;" ^
  "    if (!$wg) { $wg=Get-Command ($env:LOCALAPPDATA+'\Microsoft\WindowsApps\winget.exe') -CommandType Application -ErrorAction SilentlyContinue };" ^
  "    if ($wg) {" ^
  "      Write-Host 'Checking QEMU with WinGet. Approve the installation if requested.';" ^
  "      & $wg.Source install --id SoftwareFreedomConservancy.QEMU --exact --source winget --silent --no-upgrade;" ^
  "      $rc=$LASTEXITCODE;" ^
  "      if ($rc -eq -1978335189) { $registered=$true; Write-Host 'WinGet reports QEMU is already installed and current.' };" ^
  "      $exe=Find-Emulator;" ^
  "      if (!$exe -and !$registered -and $rc -ne 0) { Write-Host ('WinGet returned '+$rc+'. You can select an existing QEMU installation.') }" ^
  "    } else { Write-Host 'WinGet is unavailable. Install App Installer from Microsoft Store or select an existing QEMU executable.' }" ^
  "  }" ^
  "};" ^
  "if (!$exe) {" ^
  "  if ($registered) { Write-Host 'Windows reports QEMU is installed. Its system executable was not located automatically.' };" ^
  "  Write-Host 'Select qemu-system-x86_64.exe or qemu-system-i386.exe, including in the QEMU bin folder.';" ^
  "  Add-Type -AssemblyName System.Windows.Forms; $picker=New-Object System.Windows.Forms.OpenFileDialog;" ^
  "  $picker.Title='Locate QEMU for Astra'; $picker.Filter='QEMU system executables|'+($names -join ';'); $picker.InitialDirectory=$env:ProgramFiles; $picker.RestoreDirectory=$true;" ^
  "  if ($picker.ShowDialog() -ne 'OK') { Write-Host 'Cancelled. You can drag the QEMU executable onto Start-Astra.cmd.'; exit 1 };" ^
  "  $exe=Resolve-Emulator $picker.FileName; $picker.Dispose();" ^
  "  if (!$exe) {throw 'Select a QEMU x86 system executable.'}" ^
  "};" ^
  "if ($hint -or $picker) {" ^
  "  try { [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($cache)); [IO.File]::WriteAllText($cache,$exe) } catch { Write-Warning 'Could not remember the QEMU path.' }" ^
  "};" ^
  "Write-Host ('Starting Astra with '+$exe);" ^
  "$vm=Start-Process -FilePath $exe -ArgumentList '-machine pc -cpu pentium3 -m 16 -vga std -nic none -drive file=astra.img,format=raw,if=ide,index=0 -boot c -serial none -monitor none' -WorkingDirectory (Get-Location).Path -Wait -PassThru;" ^
  "if ($vm.ExitCode -ne 0) { throw ('QEMU exited with code '+$vm.ExitCode+'. Check that the disk is writable and not already open.') }"
if not "%ERRORLEVEL%"=="0" goto fail
popd
exit /b 0

:missing
echo Extract all files from Astra-x86.zip into a writable folder first.
goto fail
:extract_failed
echo Windows could not unpack the disk. Extract dist\Astra-x86.zip into a new folder and run the launcher there.
goto fail
:invalid
echo This astra.img has the wrong size. Keep a backup and extract the ZIP into a new folder.
:fail
popd
pause
exit /b 1
