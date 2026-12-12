# Run under Windows PowerShell on a clean Windows test host with Clang.
# A private PATH supplies a fake winget.exe and both QEMU names.
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$root = Join-Path ([IO.Path]::GetTempPath()) ("Astra test " + [guid]::NewGuid())
$bundle = Join-Path $root 'Astra OS'
$bin = Join-Path $root 'tool stubs'
$local = Join-Path $root 'profile'
$programs = Join-Path $root 'Program Files'
$stub = Join-Path $bin 'winget.exe'
$log = Join-Path $root 'calls.txt'
$emu = Join-Path $programs 'qemu\bin\qemu-system-x86_64.exe'
$alternate = Join-Path $root 'Custom folder\qemu-system-i386.exe'
$disk = Join-Path $bundle 'astra.img'
$source = Join-Path $repo 'Start-Astra.cmd'
$launcher = Join-Path $bundle 'Start-Astra.cmd'

function Run-Launcher([string]$Argument = '') {
    Remove-Item -LiteralPath $log -Force -ErrorAction SilentlyContinue
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $env:ComSpec
    $psi.Arguments = '/d /c ""' + $launcher + '" ' + $Argument + '"'
    $psi.UseShellExecute = $false
    $psi.RedirectStandardInput = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $vars = $psi.EnvironmentVariables
    $vars['Path'] = "$bin;$env:SystemRoot\System32"
    $vars['LOCALAPPDATA'] = $local
    $vars['ProgramFiles'] = $programs
    $vars['ProgramW6432'] = $programs
    $vars['ProgramFiles(x86)'] = $programs
    $vars['ASTRA_TEST_TARGET'] = $emu
    $vars['ASTRA_TEST_LOG'] = $log
    $vars.Remove('ASTRA_QEMU')
    if ($script:current) { $vars['ASTRA_TEST_CURRENT'] = 'yes' }
    $p = [Diagnostics.Process]::Start($psi)
    $p.StandardInput.Close()
    $out = $p.StandardOutput.ReadToEndAsync()
    $err = $p.StandardError.ReadToEndAsync()
    if (!$p.WaitForExit(30000)) { $p.Kill(); throw 'Launcher timed out' }
    Write-Host $out.Result
    if ($p.ExitCode -ne 0) { throw ("Launch failed: " + $err.Result) }
    if ($script:current -and $out.Result -notmatch 'already installed and current') { throw 'Incorrect interpretation of WinGet result' }
    $calls = @(Get-Content -LiteralPath $log)
    if ($calls[-1] -notlike '*-drive file=astra.img,format=raw,if=ide,index=0*') { throw 'Missing disk arguments' }
    return $calls
}

try {
    New-Item -ItemType Directory -Path $bin,$local,(Split-Path $emu),(Split-Path $alternate) -Force | Out-Null
    Expand-Archive -LiteralPath (Join-Path $repo 'dist\Astra-x86.zip') -DestinationPath $bundle
    if (((Get-Content -Raw $launcher) -replace '\r','') -ne ((Get-Content -Raw $source) -replace '\r','')) { throw 'Stale release ZIP' }
    $before = (Get-FileHash $disk).Hash
    & clang.exe (Join-Path $PSScriptRoot 'launcher-stub.c') -o $stub
    if ($LASTEXITCODE -ne 0) { throw 'Could not compile local test stub' }
    $script:current = $true
    $calls = @(Run-Launcher)
    if ($calls.Count -ne 2 -or $calls[0] -notmatch 'winget.exe install' -or $calls[1] -notlike "$emu *") { throw 'WinGet already-current case failed' }
    $script:current = $false
    $calls = @(Run-Launcher)
    if ($calls.Count -ne 1 -or $calls[0] -notlike "$emu *") { throw 'Existing bin folder case failed' }
    Remove-Item -LiteralPath $emu
    $calls = @(Run-Launcher)
    if ($calls.Count -ne 2 -or $calls[1] -notlike "$emu *") { throw 'First install case failed' }
    Copy-Item -LiteralPath $stub -Destination $alternate
    $calls = @(Run-Launcher ('"' + $alternate + '"'))
    if ($calls.Count -ne 1 -or $calls[0] -notlike "$alternate *") { throw 'Explicit path case failed' }
    $calls = @(Run-Launcher)
    if ($calls.Count -ne 1 -or $calls[0] -notlike "$alternate *") { throw 'Remembered path case failed' }
    if ((Get-FileHash $disk).Hash -ne $before) { throw 'Disk was replaced' }
    Write-Host 'PASS Windows launcher, current and fresh installs, bin subdirectory, custom and remembered paths'
} finally {
    Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction SilentlyContinue
}
