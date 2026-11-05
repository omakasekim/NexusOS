# =================================================================
#  NexusOS Windows Native PowerShell Launcher
#  Supports Windows 10/11 (PowerShell 5.1 & PowerShell Core 7+)
# =================================================================
$ErrorActionPreference = "Stop"
$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $ScriptDir

Write-Host "=================================================================" -ForegroundColor Cyan
Write-Host "  [LAUNCH] LAUNCHING NEXUSOS OPERATING SYSTEM (Windows Native)" -ForegroundColor Cyan
Write-Host "  Ring 0: Rust Microkernel" -ForegroundColor Yellow
Write-Host "  Ring 1: Google Carbon Device Drivers" -ForegroundColor Blue
Write-Host "  Ring 3: Go Userspace Init (PID 1) & Concurrency Gateway" -ForegroundColor Cyan
Write-Host "=================================================================" -ForegroundColor Cyan

# 1. Build Carbon Runner if missing
$CarbonBin = Join-Path $ScriptDir "carbon\bin\carbon-runner.exe"
if (-not (Test-Path $CarbonBin)) {
    Write-Host "[BUILD]  Building Carbon Driver Toolchain..." -ForegroundColor Yellow
    New-Item -ItemType Directory -Force -Path (Join-Path $ScriptDir "carbon\bin") | Out-Null
    
    if (Get-Command "clang++" -ErrorAction SilentlyContinue) {
        & clang++ -std=c++17 -O3 -I"$ScriptDir\carbon\include" -o $CarbonBin "$ScriptDir\carbon\src\carbon_cli.cpp"
    } elseif (Get-Command "g++" -ErrorAction SilentlyContinue) {
        & g++ -std=c++17 -O3 -I"$ScriptDir\carbon\include" -o $CarbonBin "$ScriptDir\carbon\src\carbon_cli.cpp"
    }
}

# 2. Build Rust Core if missing
$RustBin = Join-Path $ScriptDir "rust-core\target\release\nexus-daemon.exe"
if (-not (Test-Path $RustBin)) {
    Write-Host "[BUILD]  Building Rust SIMD Core..." -ForegroundColor Yellow
    Push-Location (Join-Path $ScriptDir "rust-core")
    cargo build --release
    Pop-Location
}

# 3. Build Rust Microkernel if missing
$KernelBin = Join-Path $ScriptDir "os-kernel\target\release\nexus-os-kernel.exe"
if (-not (Test-Path $KernelBin)) {
    Write-Host "[BUILD]  Building NexusOS Rust Microkernel..." -ForegroundColor Yellow
    Push-Location (Join-Path $ScriptDir "os-kernel")
    cargo build --release
    Pop-Location
}

# 4. Build Go Gateway if missing
$GoBin = Join-Path $ScriptDir "go-gateway\bin\nexus-gateway.exe"
if (-not (Test-Path $GoBin)) {
    Write-Host "[BUILD]  Building Go Init & Gateway..." -ForegroundColor Yellow
    Push-Location (Join-Path $ScriptDir "go-gateway")
    New-Item -ItemType Directory -Force -Path "bin" | Out-Null
    go build -o bin\nexus-gateway.exe .
    Pop-Location
}

Write-Host "[OK] All OS binaries ready!" -ForegroundColor Green

# 5. Boot Rust Microkernel (Ring 0)
Write-Host "[KERNEL]  Booting Rust Microkernel on 127.0.0.1:9092..." -ForegroundColor Yellow
$KernelProcess = Start-Process -FilePath $KernelBin -PassThru -NoNewWindow
Start-Sleep -Milliseconds 500

# 6. Start Rust Compute Engine (Port 9091)
Write-Host "[RUST] Starting Rust Compute Engine on 127.0.0.1:9091..." -ForegroundColor Yellow
$RustProcess = Start-Process -FilePath $RustBin -PassThru -NoNewWindow
Start-Sleep -Milliseconds 500

# Open Browser
Start-Job -ScriptBlock {
    Start-Sleep -Seconds 1
    Start-Process "http://localhost:8080"
} | Out-Null

Write-Host "[GO] Starting Go Userspace Init (PID 1) on http://localhost:8080..." -ForegroundColor Cyan
Write-Host "[LIVE] Web Desktop & Terminal: http://localhost:8080" -ForegroundColor Green
Write-Host "-> Press Ctrl+C to halt the operating system." -ForegroundColor White
Write-Host "=================================================================" -ForegroundColor Cyan

try {
    & $GoBin -port 8080 -rust "127.0.0.1:9091" -kernel "127.0.0.1:9092"
} finally {
    Write-Host "`n[STOP] Shutting down NexusOS Operating System..." -ForegroundColor Yellow
    if ($KernelProcess -and -not $KernelProcess.HasExited) {
        Stop-Process -Id $KernelProcess.Id -Force -ErrorAction SilentlyContinue
    }
    if ($RustProcess -and -not $RustProcess.HasExited) {
        Stop-Process -Id $RustProcess.Id -Force -ErrorAction SilentlyContinue
    }
    Write-Host "[OK] Kernel halted. Power off." -ForegroundColor Green
}
