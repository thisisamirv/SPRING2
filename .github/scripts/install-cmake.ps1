param(
    [Parameter(Mandatory = $true)]
    [string]$Destination
)

$ErrorActionPreference = 'Stop'
$version = '4.2.0'
switch ($env:RUNNER_ARCH) {
    'X64' {
        $platform = 'windows-x86_64'
        $checksum = 'cf35a516c4f5f4646b301e51c8e24b168cc012c3b1453b8f675303b54eb0ef45'
    }
    'ARM64' {
        $platform = 'windows-arm64'
        $checksum = '9eb3e88083dda569a4086c48517f5d49bd7b505dada79075ea7cb6e2ac6e0a1e'
    }
    default { throw "Unsupported CMake runner architecture: $env:RUNNER_ARCH" }
}

$name = "cmake-$version-$platform"
New-Item -ItemType Directory -Force -Path $Destination | Out-Null
$archive = Join-Path $Destination "$name.zip"
Invoke-WebRequest -Uri "https://github.com/Kitware/CMake/releases/download/v$version/$name.zip" -OutFile $archive
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $archive).Hash -ne $checksum) {
    throw "CMake archive checksum mismatch: $archive"
}
Expand-Archive -LiteralPath $archive -DestinationPath $Destination -Force
Join-Path $Destination "$name\bin"
