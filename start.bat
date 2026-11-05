@echo off
setlocal
cd /d "%~dp0"

echo =================================================================
echo   Launching NexusOS Polyglot Operating System on Windows
echo =================================================================

where powershell >nul 2>nul
if %errorlevel% equ 0 (
    powershell -ExecutionPolicy Bypass -File "%~dp0start.ps1"
    goto :eof
)

echo PowerShell not found. Launching via native batch mode...
if not exist carbon\bin\carbon-runner.exe (
    mkdir carbon\bin 2>nul
    where clang++ >nul 2>nul && (
        clang++ -std=c++17 -O3 -Icarbon\include -o carbon\bin\carbon-runner.exe carbon\src\carbon_cli.cpp
    ) || (
        where g++ >nul 2>nul && g++ -std=c++17 -O3 -Icarbon\include -o carbon\bin\carbon-runner.exe carbon\src\carbon_cli.cpp
    )
)

if not exist os-kernel\target\release\nexus-os-kernel.exe (
    cd os-kernel && cargo build --release && cd ..
)

if not exist rust-core\target\release\nexus-daemon.exe (
    cd rust-core && cargo build --release && cd ..
)

if not exist go-gateway\bin\nexus-gateway.exe (
    cd go-gateway && go build -o bin\nexus-gateway.exe . && cd ..
)

start /b "" os-kernel\target\release\nexus-os-kernel.exe
start /b "" rust-core\target\release\nexus-daemon.exe
timeout /t 1 /nobreak >nul
start http://localhost:8080
go-gateway\bin\nexus-gateway.exe -port 8080 -rust 127.0.0.1:9091 -kernel 127.0.0.1:9092
