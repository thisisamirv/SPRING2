# Heartbeat + hard timeout wrapper for Windows ARM64 unit_tests hangs.
# Prints a line every -HeartbeatSec while the child runs; kills at -TimeoutSec.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [string[]]$Arguments = @(),
    [int]$TimeoutSec = 180,
    [int]$HeartbeatSec = 10,
    [string]$Label = "unit-tests"
)

$ErrorActionPreference = "Stop"
if (-not (Test-Path -LiteralPath $Exe)) {
    throw "Executable not found: $Exe"
}

Write-Host "=== watchdog start: $Label ==="
Write-Host "exe=$Exe"
Write-Host "args=$($Arguments -join ' ')"
Write-Host "timeout_sec=$TimeoutSec heartbeat_sec=$HeartbeatSec"
Write-Host "OMP_NUM_THREADS=$($env:OMP_NUM_THREADS)"
Write-Host "KMP_AFFINITY=$($env:KMP_AFFINITY)"
Write-Host "KMP_BLOCKTIME=$($env:KMP_BLOCKTIME)"

$stdout = Join-Path $env:TEMP ("spring2_" + $Label + "_stdout.log")
$stderr = Join-Path $env:TEMP ("spring2_" + $Label + "_stderr.log")
Remove-Item -LiteralPath $stdout, $stderr -ErrorAction SilentlyContinue

$proc = Start-Process -FilePath $Exe -ArgumentList $Arguments `
    -NoNewWindow -PassThru `
    -RedirectStandardOutput $stdout `
    -RedirectStandardError $stderr

$deadline = (Get-Date).AddSeconds($TimeoutSec)
$nextBeat = (Get-Date).AddSeconds($HeartbeatSec)
while (-not $proc.HasExited) {
    if ((Get-Date) -ge $deadline) {
        Write-Host "=== watchdog TIMEOUT after ${TimeoutSec}s; killing PID $($proc.Id) ==="
        try { Stop-Process -Id $proc.Id -Force -ErrorAction Stop } catch {}
        Start-Sleep -Seconds 1
        Write-Host "--- stdout (tail) ---"
        if (Test-Path $stdout) { Get-Content $stdout -Tail 80 }
        Write-Host "--- stderr (tail) ---"
        if (Test-Path $stderr) { Get-Content $stderr -Tail 80 }
        exit 95
    }
    if ((Get-Date) -ge $nextBeat) {
        $elapsed = [int]((Get-Date) - $proc.StartTime).TotalSeconds
        $outBytes = if (Test-Path $stdout) { (Get-Item $stdout).Length } else { 0 }
        $errBytes = if (Test-Path $stderr) { (Get-Item $stderr).Length } else { 0 }
        Write-Host ("heartbeat t={0}s alive=1 stdout_bytes={1} stderr_bytes={2}" -f `
                $elapsed, $outBytes, $errBytes)
        $nextBeat = (Get-Date).AddSeconds($HeartbeatSec)
    }
    Start-Sleep -Milliseconds 500
}

$proc.WaitForExit()
$exitCode = $proc.ExitCode
Write-Host "=== watchdog child exited code=$exitCode after $([int]((Get-Date) - $proc.StartTime).TotalSeconds)s ==="
Write-Host "--- stdout ---"
if (Test-Path $stdout) { Get-Content $stdout }
Write-Host "--- stderr ---"
if (Test-Path $stderr) { Get-Content $stderr }
exit $exitCode
