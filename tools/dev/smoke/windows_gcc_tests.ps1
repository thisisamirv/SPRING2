param(
    [Parameter(Mandatory = $true)][string]$BuildDir,
    [Parameter(Mandatory = $true)][string]$DumpTool,
    [int]$TimeoutSeconds = 900
)

$ErrorActionPreference = 'Stop'
if ($TimeoutSeconds -le 0) { throw 'TimeoutSeconds must be positive' }
if (-not (Test-Path -LiteralPath $DumpTool)) { throw "ProcDump not found: $DumpTool" }
$buildPath = (Resolve-Path -LiteralPath $BuildDir).Path
$diagnostics = Join-Path $buildPath 'hang-diagnostics'
New-Item -ItemType Directory -Force -Path $diagnostics | Out-Null

$ctestExe = (Get-Command ctest.exe -ErrorAction Stop).Source
$ctest = Start-Process -FilePath $ctestExe -ArgumentList @(
    '--test-dir', "`"$buildPath`"", '--output-on-failure', '--verbose'
) -NoNewWindow -PassThru
$null = $ctest.Handle
if ($ctest.WaitForExit($TimeoutSeconds * 1000)) {
    $ctest.WaitForExit()
    exit $ctest.ExitCode
}

Write-Warning "CTest did not exit within $TimeoutSeconds seconds; collecting process dumps."
$processes = @(Get-CimInstance Win32_Process)
$tree = @($processes | Where-Object { $_.ProcessId -eq $ctest.Id })
$parents = @($ctest.Id)
while ($parents.Count -gt 0) {
    $children = @($processes | Where-Object {
            $_.ParentProcessId -in $parents -and $_.ProcessId -notin $tree.ProcessId
        })
    $tree += $children
    $parents = @($children | Select-Object -ExpandProperty ProcessId)
}
$tree | Select-Object ProcessId, ParentProcessId, Name, ExecutablePath |
Export-Csv -NoTypeInformation -Path (Join-Path $diagnostics 'process-tree.csv')

try {
    foreach ($process in $tree) {
        $dumpPath = Join-Path $diagnostics "$($process.Name)-$($process.ProcessId).dmp"
        & $DumpTool -accepteula -mm -at 30 $process.ProcessId $dumpPath
        if ($LASTEXITCODE -ne 0) {
            Write-Warning "ProcDump failed for PID $($process.ProcessId): exit $LASTEXITCODE"
        }
    }
}
finally {
    foreach ($process in ($tree | Sort-Object CreationDate -Descending)) {
        if (Get-Process -Id $process.ProcessId -ErrorAction SilentlyContinue) {
            Stop-Process -Id $process.ProcessId -Force -ErrorAction Continue
        }
    }
}
throw "Windows GCC tests timed out; inspect the windows-gcc-hang-diagnostics artifact."
