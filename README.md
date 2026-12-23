# NexusOS

> Also available in Korean: [README.ko.md](README.ko.md)

![Go](https://img.shields.io/badge/Go-gateway-00ADD8?logo=go&logoColor=white)
![Rust](https://img.shields.io/badge/Rust-services-DEA584?logo=rust&logoColor=white)
![Carbon](https://img.shields.io/badge/Carbon-interpreted%20subset-4285F4)
![License](https://img.shields.io/badge/License-MIT%20(100%25%20Free)-green)

NexusOS shows how an operating system could be split between languages: a Rust kernel, device drivers in Carbon and a Go userspace. It is a **simulation made of ordinary processes**, for learning and experiments. It does not boot, does not touch hardware and does not isolate anything: the "rings" are labels in a process table.

What is real:

- **An interpreter for a subset of [Carbon](https://github.com/carbon-language/carbon-lang)**, written in C++17 without dependencies: lexer, parser, syntax tree as JSON, and a runtime with exact integer widths, block scopes and limits against hostile source.
- **A kernel simulation in Rust**: process table, round-robin scheduler model driven by a 100 Hz tick, in-memory file system with a generated `/proc`, kernel log, and system calls as text lines over TCP.
- **A compute daemon in Rust** and the same three algorithms in Go and Carbon, so that results can be compared.
- **A gateway in Go** with a REST API, a shell for the kernel simulation, a telemetry stream and a web page.

## How the parts connect

```
Browser ── HTTP, SSE ──> go-gateway (127.0.0.1:8080)
                           ├── TCP 9092 ──> os-kernel      kernel simulation (Rust)
                           ├── TCP 9091 ──> rust-core      compute daemon (Rust)
                           └── process ───> carbon-runner  Carbon interpreter (C++)
```

| Directory | Contents |
| :--- | :--- |
| `carbon/` | Interpreter (`src/`), unit tests, benchmark and demo kernels |
| `os-carbon-drivers/` | Four driver kernels and the simulated hardware they talk to |
| `os-kernel/` | Kernel simulation: `kernel.rs`, `scheduler.rs`, `vfs.rs` |
| `rust-core/` | Compute daemon |
| `go-gateway/` | Gateway, shell and web page |

## Quick start

Needs a C++17 compiler, make, Rust and Go 1.22 or later.

```bash
./start.sh          # macOS and Linux
.\start.ps1         # Windows PowerShell
```

The launcher builds what is missing, starts both Rust services and the gateway, and opens `http://localhost:8080`. Set `NEXUS_NO_BROWSER=1` to keep `start.sh` from opening a browser.

```bash
make build                 # everything
make test                  # tests in all three languages
make -C carbon sanitize    # interpreter tests under ASan and UBSan
```

## The Carbon interpreter

```bash
carbon/bin/carbon-runner --file carbon/kernels/matrix_transform.carbon --run RunMatrixBenchmark --arg 1000
carbon/bin/carbon-runner --file os-carbon-drivers/kernels/serial_uart.carbon --run DriverSelfTest --arg 1016
carbon/bin/carbon-runner --file my.carbon --ast
```

`--arg` can be repeated and takes a whole number, a decimal number, `true`, `false` or text. `--max-steps <n>` stops long runs. The answer is one line of JSON. Exit status: 0 success, 1 unusable input, 2 the function failed.

Supported:

- `fn`, `var`, `let`, `if` / `else if` / `else`, `while`, `return`, recursion
- `i8` to `i64`, `u8` to `u64`, `f32`, `f64`, `bool`, `String` (compare only), `auto`, casts with `as`
- arithmetic, comparison, bit operators, `and` / `or` / `not` (also `&&`, `||`, `!`), `+=`, `-=`
- decimal, `0x` and `0b` integers with `_`, floats with exponents, character literals
- `package`, `import` and `choice` are parsed; `class` is skipped

Rules worth knowing: integer overflow wraps. In mixed arithmetic the wider type wins, and unsigned at equal width. An `f32` is rounded when it is stored, intermediate results are `f64`. Parameters and `let` cannot be assigned. Division by zero, shifts outside the width, unknown names and unknown types are errors.

Not supported: classes, generics, arrays, pointers, `for`, `break`, `match`, C++ headers in general. `Cpp.` reaches a fixed list of functions from `polyglot_bridge.h` and `carbon_hardware_bridge.h`. This project is not the Carbon toolchain and is not affiliated with it.

## The benchmarks

The page runs a dot product, a sensor filter and a hash mixing loop in Go, Rust and Carbon, and reports whether the three results agree (relative difference at most 1e-6). Go and Rust are compiled while Carbon is interpreted, here several hundred times slower. That says nothing about the speed of the real Carbon compiler. The hash is murmur-style mixing and not cryptographic.

The Rust version uses `.zip()`. With optimization, rustc generates the same machine code for it as for an index loop over the common length: neither has bounds checks, the additions stay in order, and there is no fused multiply-add.

## Safety

The gateway listens on `127.0.0.1` because it runs submitted Carbon code. `-host 0.0.0.0` exposes it to the network deliberately, without any login. Carbon code has no access to files or the network. Every run ends after 30 s, custom snippets also after 50,000,000 steps.

## REST API

| Endpoint | Method | Description |
| :--- | :--- | :--- |
| `/api/status` | `GET` | State of the gateway, both Rust services and the Carbon runner |
| `/api/benchmark` | `POST` | Runs the three benchmarks. Sizes: `matrix_iters` and `telemetry_samples` up to 1,000,000, `crypto_blocks` up to 50,000 |
| `/api/carbon/files` | `GET` | Lists available `.carbon` kernel files |
| `/api/carbon/file?name=...` | `GET` | Returns file contents and parsed AST for a specific Carbon kernel |
| `/api/carbon/run` | `POST` | Runs a function of a bundled kernel file (`file`, `function`, `arg`) |
| `/api/carbon/custom` | `POST` | Interprets the Carbon code in the request body (`source`, `function`, `arg`) |
| `/api/telemetry/stream` | `GET` | Server-sent events: simulated sensor values with the Carbon kernel's risk score |
| `/api/os/exec` | `POST` | Runs one shell command (`command`) against the kernel simulation |
| `/api/os/status` | `GET` | Identity, memory and drivers of the kernel simulation |

`POST` requests need `Content-Type: application/json` and at most 1 MiB. Errors are JSON objects with an `error` field. The API sends no CORS headers, and while it listens on a loopback address it refuses foreign `Host` headers, so other websites cannot run code through your browser.

---

## License & Attribution
Free and Open Source under the MIT License. Designed and engineered for high-performance polyglot systems research.
