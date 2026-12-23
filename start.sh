#!/usr/bin/env bash
set -e

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$DIR"

echo "================================================================="
echo "  NexusOS polyglot demo: Go gateway, Rust services, Carbon interpreter"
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
    echo "[BUILD]  Building Go gateway..."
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
    status=$?
    trap - INT TERM EXIT
    echo ""
    echo "[STOP] Stopping..."
    if [ -n "$KERNEL_PID" ]; then
        kill "$KERNEL_PID" 2>/dev/null || true
    fi
    if [ -n "$RUST_PID" ]; then
        kill "$RUST_PID" 2>/dev/null || true
    fi
    exit "$status"
}

trap cleanup EXIT
trap "exit 130" INT
trap "exit 143" TERM

# 2. Boot Rust Microkernel (Ring 0)
echo "[KERNEL] Starting the Rust kernel simulation on 127.0.0.1:9092..."
"$KERNEL_BIN" &
KERNEL_PID=$!
sleep 0.5

# 3. Start Rust Compute Engine on 127.0.0.1:9091
echo "[RUST] Starting Rust compute daemon on 127.0.0.1:9091..."
"$RUST_BIN" &
RUST_PID=$!
sleep 0.5

# 4. Start the Go web gateway on Port 8080
echo "[GO] Starting Go gateway on http://localhost:8080..."
echo ""
echo "[LIVE] Interactive OS Web Terminal: http://localhost:8080"
echo "-> Press Ctrl+C to stop."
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

if [ -z "${NEXUS_NO_BROWSER:-}" ]; then
    open_browser &
fi

"$GO_BIN" -port 8080 -rust "127.0.0.1:9091" -kernel "127.0.0.1:9092"
