$ErrorActionPreference = "Stop"

$msysRoot = if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { "C:\msys64" }
$ucrtShell = Join-Path $msysRoot "usr\bin\bash.exe"
if (-not (Test-Path $ucrtShell)) {
    throw "MSYS2 was not found at $msysRoot. Install MSYS2 or set MSYS2_ROOT."
}

$projectRoot = (Resolve-Path (Split-Path -Parent $MyInvocation.MyCommand.Path)).Path
$msysProjectRoot = (& $ucrtShell -lc "cygpath -u '$projectRoot'").Trim()
if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($msysProjectRoot)) {
    throw "Could not convert the project path for MSYS2."
}

$ucrtTerminal = Join-Path $msysRoot "ucrt64.exe"
if (-not (Test-Path $ucrtTerminal)) {
    throw "MSYS2 UCRT64 terminal was not found at $ucrtTerminal."
}

$command = "export MSYSTEM=UCRT64; export CHERE_INVOKING=1; export PATH=/ucrt64/bin:/usr/bin:/bin; bash '$msysProjectRoot/build-windows-msys2.sh'"
& $ucrtShell -lc $command
if ($LASTEXITCODE -ne 0) {
    throw "MSYS2/MinGW build failed with exit code $LASTEXITCODE."
}

Write-Host "Windows desktop app: $projectRoot\build-windows\lan-kvm-desktop.exe"
