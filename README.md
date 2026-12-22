# NexusOS: Polyglot Microkernel & Operating System Architecture

> Also available in Korean: [README.ko.md](README.ko.md)

### Rust Microkernel Core (Ring 0) &bull; Google Carbon Device Drivers (Ring 1) &bull; Go Userspace Init (PID 1 / Ring 3)

![NexusOS Architecture](https://img.shields.io/badge/OS-NexusOS%20Microkernel-purple)
![Platform](https://img.shields.io/badge/Platform-Windows%20%7C%20macOS%20%7C%20Linux-brightgreen)
![Go](https://img.shields.io/badge/Go-1.27%20PID%201%20Init-00ADD8?logo=go&logoColor=white)
![Rust](https://img.shields.io/badge/Rust-1.99%20Microkernel%20Core-DEA584?logo=rust&logoColor=white)
![Carbon](https://img.shields.io/badge/Google%20Carbon-Device%20Drivers-4285F4?logo=google&logoColor=white)
![License](https://img.shields.io/badge/License-MIT%20(100%25%20Free)-green)

**NexusOS** is an experimental, production-ready polyglot operating system designed to structure a modern OS across hardware privilege rings using the ideal programming language for each level:

1. **Ring 0 (Kernel Space — Rust)**: Bare-metal microkernel core. Manages physical memory page tables, process control blocks (PCBs), preemptive round-robin task scheduler, interrupt descriptor table (IDT), Virtual File System (VFS: `/proc`, `/dev`, `/etc`), and system call dispatcher.
2. **Ring 1 (Driver Space — Google Carbon Language)**: Hardware device drivers written in authentic `.carbon`. Direct memory-mapped I/O (MMIO), video framebuffer terminal, 16550 UART serial controller, PIT hardware timers, and NVMe block storage with seamless zero-overhead C++ hardware bridges.
3. **Ring 3 (Userspace — Go)**: PID 1 system supervisor (`systemd`/`init` equivalent), virtual TTY shell, networking gateway, and live streaming web dashboard.

---

## Operating System Ring Architecture

```
┌────────────────────────────────────────────────────────────────────────┐
│  RING 3: USERSPACE & ORCHESTRATION (Go - PID 1)                        │
│  • nexus_init (PID 1 supervisor) & /bin/sh interactive TTY shell       │
│  • Virtual File System access (/proc, /dev, /etc, /bin)                │
│  • REST API gateway & real-time WebSocket / SSE telemetry              │
└───────────────────────────────────┬────────────────────────────────────┘
                                    │ (Syscall Interface: SYS_WRITE, SYS_SPAWN, ...)
                                    ▼
┌────────────────────────────────────────────────────────────────────────┐
│  RING 1: DEVICE DRIVERS & HARDWARE BUS (Google Carbon Language)        │
│  • vga_framebuffer.carbon (Display memory mapping & text cursor)       │
│  • serial_uart.carbon (16550 UART COM1 serial controller @ 0x3F8)      │
│  • hardware_timer.carbon (8253 PIT clock oscillator & tick calibrator) │
│  • block_device.carbon (64MB NVMe/SATA RAMDisk block device)           │
└───────────────────────────────────┬────────────────────────────────────┘
                                    │ (Direct MMIO / Port I/O Bridge)
                                    ▼
┌────────────────────────────────────────────────────────────────────────┐
│  RING 0: BARE-METAL MICROKERNEL (Rust Core - Port 9092)                │
│  • Preemptive Round-Robin Task Scheduler (PCBs, context switching)     │
│  • Memory Management Unit (4KB Paging, Page Frames, Slab Allocator)    │
│  • Virtual File System (VFS: Inodes, ProcFS, DevFS, RamDisk)           │
│  • Interrupt Descriptor Table (IDT) & dmesg ring buffer logging        │
└────────────────────────────────────────────────────────────────────────┘
```

---

## Tech Stack & Language Roles

| Layer | Language | Paradigm & Memory Model | Primary Responsibility |
| :--- | :--- | :--- | :--- |
| **Edge Gateway** | **Go (Golang)** | Concurrent CSP, Tri-Color Concurrent GC | Network ingress, SSE telemetry streaming, HTTP routing, concurrency orchestrator |
| **Compute Core** | **Rust** | Systems, Compile-time Affine Ownership (Borrow Checker) | SIMD tensor transformations, lock-free ring buffers, cryptographic hashing |
| **Successor Kernels** | **Google Carbon** | Modern C++ Successor, Direct Memory Layout | Carbon syntax parsing, AST execution, seamless zero-wrap C++ bridge (`import Cpp`) |

---

## Directory Structure

```
polyglot-system/
├── os-kernel/                           # NexusOS Rust Microkernel Core (Ring 0)
│   ├── Cargo.toml                       # Produces microkernel daemon & cdylib
│   └── src/
│       ├── kernel.rs                    # Microkernel state, dmesg ring, syscalls
│       ├── scheduler.rs                 # Round-robin preemptive scheduler & PCBs
│       ├── vfs.rs                       # Virtual File System (/proc, /dev, /etc)
│       └── main.rs                      # Microkernel TCP IPC Server (Port 9092)
│
├── os-carbon-drivers/                   # Google Carbon Device Drivers (Ring 1)
│   ├── kernels/
│   │   ├── vga_framebuffer.carbon       # Video text terminal memory driver
│   │   ├── serial_uart.carbon           # 16550 UART COM1 serial driver
│   │   ├── hardware_timer.carbon        # PIT timer & oscillator tick driver
│   │   └── block_device.carbon          # NVMe/SATA RAMDisk block device driver
│   └── include/
│       └── carbon_hardware_bridge.h     # Port I/O and memory mapping C++ bridge
│
├── carbon/                              # Google Carbon Toolchain & Kernels
│   ├── kernels/                         # 4D vector, filter, & crypto kernels
│   ├── src/                             # Carbon lexer, parser, & runtime engine
│   └── Makefile                         # Clang++ compilation
│
├── rust-core/                           # Rust SIMD Compute Core & Daemon (Port 9091)
│   └── src/                             # Lock-free ring buffer, SIMD, crypto ledger
│
├── go-gateway/                          # Go Userspace Init (PID 1) & Web Dashboard (Port 8080)
│   ├── main.go                          # HTTP server, syscall router, SSE broadcaster
│   ├── engine/                          # KernelClient, RustClient, CarbonRunner
│   └── static/                          # Interactive OS Desktop & Virtual Terminal UI
│
├── Makefile                             # Unified build & test commands (Unix/macOS/Windows)
├── start.sh                             # macOS / Linux / Unix launcher script
├── start.ps1                            # Windows native PowerShell launcher
├── start.bat                            # Windows Command Prompt batch launcher
└── README.md                            # System documentation
```

---

## Quick Start (Windows, macOS & Linux)

### On macOS / Linux / Unix
```bash
cd polyglot-system
./start.sh
```
*(Or `./run_polyglot.sh` from the workspace root).*

### On Windows (PowerShell or CMD)
```powershell
cd polyglot-system
.\start.ps1
```
*(Or double-click `run_polyglot.bat` from File Explorer).*

The launcher automatically compiles the Carbon toolchain, builds the Rust daemon with optimizations, compiles the Go gateway, launches both microservices, and opens the live web dashboard in your default browser at:
-> **`http://localhost:8080`**

The gateway listens on `127.0.0.1` only, because `/api/carbon/custom` runs submitted Carbon code. Pass `-host 0.0.0.0` to `nexus-gateway` to expose it on the network deliberately. Every `carbon-runner` call has a 30 s timeout, and custom snippets also get a 50,000,000-step budget (`carbon-runner --max-steps <n>`).

### Manual Build & Test via Make / CMake
```bash
# Build all components (Carbon, Rust, Go)
make build

# Run unit and integration tests across all 3 languages
make test

# Carbon interpreter unit tests, plain and under ASan + UBSan
make -C carbon test-unit
make -C carbon sanitize

# Start the full polyglot stack
make run
```

---

## Zip-Accelerated Equations: Why `.zip()` is Faster

In linear algebra and high-throughput telemetry evaluation, calculating vector dot products and envelope distances using index-based loops (`a[i] * b[i]`) forces compilers to insert **runtime bounds checks** on each element unless it can mathematically prove loop boundaries.

Using pairwise `.zip()` iteration (e.g., `a.iter().zip(b.iter())`):
1. **Bounds Check Elimination**: Evaluates `min(a.len(), b.len())` upfront, completely removing per-element bounds checking branches in inner loops.
2. **LLVM Auto-Vectorization**: LLVM recognizes iterator zip folds and generates unrolled **SIMD FMA (Fused Multiply-Add)** vector instructions (AVX2/AVX-512 on x86, NEON on ARM).
3. **Multi-Vector Pipelines**: Evaluates complex equations such as `zip(signals, thresholds, weights)` in a single branchless vectorized pipeline.

---

## Key Features

### 1. Tri-Language Benchmark Arena
Run identical algorithms simultaneously across **Go**, **Rust**, and **Carbon** with exact parameter seeds:
- **4D Vector Dot-Product**: Compares SIMD linear algebra speed and floating-point throughput.
- **Sensor Anomaly Detection**: Tests conditional filtering, state decay, and multi-axis thresholds.
- **Cryptographic Hasher**: Evaluates raw bitwise operations and loop throughput.
- **Mathematical Parity**: Validates that all three languages produce mathematically identical results (down to 6 decimal places).

### 2. Interactive Google Carbon Studio & In-Browser IDE
- Inspect genuine Google Carbon Language source files (`.carbon`).
- Edit Carbon code in real time in the in-browser editor.
- Click **"Execute Kernel"** to run the Carbon code through the Carbon Lexer, Parser, and Runtime, observing direct zero-overhead calls to C++ headers.
- Click **"Inspect Carbon AST"** to explore the JSON Abstract Syntax Tree generated from the Carbon grammar.

### 3. Real-Time Telemetry Stream (SSE at 4 Hz)
- The Go gateway continuously simulates incoming high-frequency telemetry data (Temperature, Pressure, Vibration).
- Streams flow into the Rust lock-free ring buffer and are evaluated against safety envelopes by the Carbon risk filter.
- Live canvas visualizer draws smooth multi-series sparklines in real time.

---

## Polyglot REST API Reference

| Endpoint | Method | Description |
| :--- | :--- | :--- |
| `/api/status` | `GET` | Returns runtime health, Goroutines, Rust IPC status, and Carbon toolchain state |
| `/api/benchmark` | `POST` | Triggers tri-language side-by-side benchmark with custom iteration counts |
| `/api/carbon/files` | `GET` | Lists available `.carbon` kernel files |
| `/api/carbon/file?name=...` | `GET` | Returns file contents and parsed AST for a specific Carbon kernel |
| `/api/carbon/run` | `POST` | Executes a specific Carbon function with arguments |
| `/api/carbon/custom` | `POST` | Compiles and executes custom Carbon code provided in the request body |
| `/api/telemetry/stream` | `GET` | Server-Sent Events (SSE) feed of live sensor data and Carbon risk scores |

---

## License & Attribution
Free and Open Source under the MIT License. Designed and engineered for high-performance polyglot systems research.
