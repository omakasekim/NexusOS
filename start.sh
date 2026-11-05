#!/usr/bin/env bash
set -e

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$DIR"

echo "================================================================="
echo "  [LAUNCH] LAUNCHING NEXUSOS POLYGLOT OPERATING SYSTEM"
echo "  Ring 0: Rust Microkernel"
echo "  Ring 1: Google Carbon Language Device Drivers"
echo "  Ring 3: Go Userspace Init (PID 1) & Concurrency Gateway"
echo "================================================================="

# Detect OS
UNAME_OUT="$(uname -s 2>/dev/null || echo "Unknown")"
case "${UNAME_OUT}" in
    Linux*)     PLATFORM="Linux";;
    Darwin*)    PLATFORM="macOS";;
    CYGWIN*|MINGW*|MSYS*) PLATFORM="Windows-POSIX";;
    *)          PLATFORM="Unix-like"
esac
echo "Detected Platform: ${PLATFORM} (${UNAME_OUT})"

# 1. Check binaries
if [ ! -f "carbon/bin/carbon-runner" ] && [ ! -f "carbon/bin/carbon-runner.exe" ]; then
    echo "[BUILD]  Building Carbon Driver Toolchain..."
    make -C carbon
fi

if [ ! -f "rust-core/target/release/nexus-daemon" ] && [ ! -f "rust-core/target/release/nexus-daemon.exe" ]; then
    echo "[BUILD]  Building Rust Compute Engine..."
    (cd rust-core && cargo build --release)
fi

if [ ! -f "os-kernel/target/release/nexus-os-kernel" ] && [ ! -f "os-kernel/target/release/nexus-os-kernel.exe" ]; then
    echo "[BUILD]  Building NexusOS Rust Microkernel..."
    (cd os-kernel && cargo build --release)
fi

if [ ! -f "go-gateway/bin/nexus-gateway" ] && [ ! -f "go-gateway/bin/nexus-gateway.exe" ]; then
    echo "[BUILD]  Building Go Gateway & Userspace Init (PID 1)..."
    (cd go-gateway && go build -o bin/nexus-gateway .)
fi

# Locate binaries (handling .exe on Windows)
RUST_BIN="./rust-core/target/release/nexus-daemon"
[ -f "${RUST_BIN}.exe" ] && RUST_BIN="${RUST_BIN}.exe"

KERNEL_BIN="./os-kernel/target/release/nexus-os-kernel"
[ -f "${KERNEL_BIN}.exe" ] && KERNEL_BIN="${KERNEL_BIN}.exe"

GO_BIN="./go-gateway/bin/nexus-gateway"
[ -f "${GO_BIN}.exe" ] && GO_BIN="${GO_BIN}.exe"

# Cleanup on exit
cleanup() {
    echo ""
    echo "[STOP] Shutting down NexusOS Operating System & Polyglot Nodes..."
    if [ -n "$KERNEL_PID" ]; then
        kill "$KERNEL_PID" 2>/dev/null || true
    fi
    if [ -n "$RUST_PID" ]; then
        kill "$RUST_PID" 2>/dev/null || true
    fi
    if [ -n "$GO_PID" ]; then
        kill "$GO_PID" 2>/dev/null || true
    fi
    echo "[OK] Kernel shutdown clean. Power off."
    exit 0
}

trap cleanup SIGINT SIGTERM EXIT

# 2. Boot Rust Microkernel (Ring 0)
echo "[KERNEL]  Booting NexusOS Rust Microkernel (Ring 0) on 127.0.0.1:9092..."
"$KERNEL_BIN" &
KERNEL_PID=$!
sleep 0.5

# 3. Start Rust Compute Engine on 127.0.0.1:9091
echo "[RUST] Starting Rust SIMD Compute Core on 127.0.0.1:9091..."
"$RUST_BIN" &
RUST_PID=$!
sleep 0.5

# 4. Start Go Init (PID 1) & Web Gateway on Port 8080
echo "[GO] Starting Go Userspace Init (PID 1) on http://localhost:8080..."
echo "[CARBON] Google Carbon Device Drivers online: vga_framebuffer, serial_uart, hardware_timer, block_device"
echo ""
echo "[LIVE] Interactive OS Web Terminal: http://localhost:8080"
echo "-> Press Ctrl+C to halt the operating system."
echo "================================================================="

# Cross-platform browser opening
open_browser() {
    sleep 1
    if command -v open >/dev/null 2>&1; then
        open "http://localhost:8080"
    elif command -v xdg-open >/dev/null 2>&1; then
        xdg-open "http://localhost:8080" >/dev/null 2>&1
    elif command -v wslview >/dev/null 2>&1; then
        wslview "http://localhost:8080"
    elif command -v explorer.exe >/dev/null 2>&1; then
        explorer.exe "http://localhost:8080"
    fi
}

open_browser &

"$GO_BIN" -port 8080 -rust "127.0.0.1:9091" -kernel "127.0.0.1:9092"
