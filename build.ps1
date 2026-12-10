param(
    [switch]$DebugBuild
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$buildDir = Join-Path $root "build"
if (-not (Test-Path $buildDir)) {
    New-Item -ItemType Directory -Path $buildDir | Out-Null
}

$resObj = Join-Path $buildDir "app_res.o"
Write-Host "[1/2] Compiling Windows manifest & resources..." -ForegroundColor Cyan
& windres (Join-Path $root "res\app.rc") -O coff -o $resObj
if ($LASTEXITCODE -ne 0) { throw "windres failed" }

$sources = @(
    (Join-Path $root "src\main.cpp"),
    (Join-Path $root "src\config.cpp"),
    (Join-Path $root "src\ddc_controller.cpp"),
    (Join-Path $root "src\camera_sensor.cpp"),
    (Join-Path $root "src\brightness_engine.cpp"),
    (Join-Path $root "src\ui_window.cpp"),
    $resObj
)

$outExe = Join-Path $buildDir "AutoDDC.exe"

$flags = @(
    "-std=c++20",
    "-D_WIN32_WINNT=0x0A00",
    "-DUNICODE",
    "-D_UNICODE",
    "-DWIN32_LEAN_AND_MEAN",
    "-DNOMINMAX",
    "-Wall",
    "-Wextra",
    "-municode",
    "-mwindows"
)

if ($DebugBuild) {
    $flags += @("-g", "-O0")
} else {
    $flags += @("-Os", "-s", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections", "-static", "-static-libgcc", "-static-libstdc++")
}

$libs = @(
    "-ldxva2",
    "-lmf",
    "-lmfplat",
    "-lmfreadwrite",
    "-lmfuuid",
    "-lole32",
    "-luuid",
    "-lcomctl32",
    "-lshell32",
    "-ladvapi32",
    "-luser32",
    "-lgdi32"
)

Write-Host "[2/2] Compiling AutoDDC.exe..." -ForegroundColor Cyan
& g++ @flags @sources -o $outExe @libs
if ($LASTEXITCODE -ne 0) { throw "g++ build failed" }

$sizeKB = [math]::Round((Get-Item $outExe).Length / 1KB, 1)
Write-Host "Build succeeded: $outExe ($sizeKB KB)" -ForegroundColor Green
