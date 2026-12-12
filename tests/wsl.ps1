# This runs against a disposable copy of the release, never a user's disk.
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$testDir = Join-Path ([IO.Path]::GetTempPath()) ('Astra WSL ' + [guid]::NewGuid())
Expand-Archive -LiteralPath (Join-Path $repo 'dist\Astra-x86.zip') -DestinationPath $testDir
foreach ($file in 'Start-Astra-WSL.cmd','start-astra.sh') {
    $actual = Get-Content -Raw -LiteralPath (Join-Path $testDir $file)
    $source = Get-Content -Raw -LiteralPath (Join-Path $repo $file)
    if (($actual -replace '\r','') -ne ($source -replace '\r','')) {throw "Stale $file in ZIP"}
    if ($file -like '*.sh' -and $actual.Contains([char]13)) {throw 'Bash script has CRLF line endings'}
}

function Boot([string]$Command, [string]$Expected) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $env:ComSpec
    $psi.Arguments = '/d /c ""' + (Join-Path $testDir 'Start-Astra-WSL.cmd') + '" --headless"'
    $psi.UseShellExecute = $false
    $psi.RedirectStandardInput = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $proc = [Diagnostics.Process]::Start($psi)
    $stdout = $proc.StandardOutput.ReadToEndAsync()
    $stderr = $proc.StandardError.ReadToEndAsync()
    Start-Sleep -Seconds 5
    if (!$proc.HasExited) {
        $proc.StandardInput.WriteLine($Command)
        $proc.StandardInput.Flush()
        Start-Sleep -Seconds 3
        if (!$proc.HasExited) {
            $proc.StandardInput.WriteLine('poweroff')
            $proc.StandardInput.Flush()
        }
    }
    if (!$proc.WaitForExit(30000)) { $proc.Kill(); throw 'Timed out waiting for Astra' }
    Write-Host $stdout.Result
    Write-Host $stderr.Result
    if ($proc.ExitCode -or !$stdout.Result.Contains($Expected) -or !$stdout.Result.Contains('Stopping Astra.')) {
        throw "WSL boot failed. Expected $Expected"
    }
}

try {
    Boot 'selftest' 'All tests passed.'
    Boot 'echo persistent > wsl-check' 'Astra 0.1'
    Boot 'cat wsl-check' 'persistent'
    Write-Host 'PASS WSL packaged launcher, guest preemption, I/O, shutdown and disk persistence'
} finally {
    Remove-Item -LiteralPath $testDir -Recurse -Force -ErrorAction SilentlyContinue
}
