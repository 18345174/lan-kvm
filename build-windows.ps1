$ErrorActionPreference = "Stop"

$projectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$buildDir = Join-Path $projectRoot "build-windows"

if (-not $env:VCPKG_ROOT) {
    throw "VCPKG_ROOT is not set. Install vcpkg and set VCPKG_ROOT to its directory."
}

$toolchain = Join-Path $env:VCPKG_ROOT "scripts/buildsystems/vcpkg.cmake"
if (-not (Test-Path $toolchain)) {
    throw "vcpkg toolchain file not found: $toolchain"
}

& cmake -S $projectRoot -B $buildDir -G "Visual Studio 17 2022" -A x64 `
    "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
    "-DVCPKG_MANIFEST_MODE=ON"
if ($LASTEXITCODE -ne 0) {
    throw "CMake configuration failed with exit code $LASTEXITCODE. Install Visual Studio 2022 C++ tools and check VCPKG_ROOT."
}

& cmake --build $buildDir --config Release --target lan-kvm-desktop lan-kvm-agent lan-kvm-tests
if ($LASTEXITCODE -ne 0) {
    throw "Windows build failed with exit code $LASTEXITCODE."
}

& ctest --test-dir $buildDir -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) {
    throw "Windows tests failed with exit code $LASTEXITCODE."
}

$desktopApp = Join-Path $buildDir "Release/lan-kvm-desktop.exe"
$agentApp = Join-Path $buildDir "Release/lan-kvm-agent.exe"
if (-not (Test-Path $desktopApp) -or -not (Test-Path $agentApp)) {
    throw "Build completed without producing the expected executables."
}

Write-Host "Windows desktop app: $desktopApp"
Write-Host "Command-line agent:  $agentApp"
