# Build one firmware variant in its own ESP-IDF configuration directory.
[CmdletBinding()]
param(
    [ValidateRange(0,6)][int]$Mode = 5,
    [string]$Port = 'COM7',
    [switch]$Flash,
    [switch]$Monitor
)
$ErrorActionPreference = 'Stop'
if (-not $env:IDF_PATH -or -not $env:IDF_PYTHON_ENV_PATH) {
    throw 'Open ESP-IDF v6.1 PowerShell before running this script.'
}
$python = Join-Path $env:IDF_PYTHON_ENV_PATH 'Scripts\python.exe'
$idf = Join-Path $env:IDF_PATH 'tools\idf.py'
$variant = @('native','m1','m2','m3','m4','domain','m6')[$Mode]
$buildDir = "build/$variant"
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    $defaults = 'sdkconfig.defaults'
    if ($Mode -eq 0) {
        $defaults += ';kernel/native.defaults'
    } elseif ($Mode -ne 5) {
        New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
        $overlay = "$buildDir/mode.defaults"
        Set-Content -LiteralPath $overlay -Value "CONFIG_FREERTOS_MEMDOM_MODE=$Mode" -Encoding ascii
        $defaults += ";$overlay"
    }
    & $python $idf -B $buildDir -D "SDKCONFIG_DEFAULTS=$defaults" build
    if ($LASTEXITCODE -ne 0) { throw "Build failed for M$Mode" }
    & $python tools/verify_kernel.py $buildDir $Mode
    if ($LASTEXITCODE -ne 0) { throw 'Unexpected kernel or build mode. Check sdkconfig and the build directory.' }
    $actions = @()
    if ($Flash) { $actions += 'flash' }
    if ($Monitor) { $actions += 'monitor' }
    if ($actions) {
        & $python $idf -B $buildDir -p $Port @actions
        if ($LASTEXITCODE -ne 0) { throw "ESP-IDF failed on $Port" }
    }
} finally {
    Pop-Location
}
