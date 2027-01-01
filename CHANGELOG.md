# Changelog

## [0.4.1] - 2027-01-02

### Fixed
- **Wrong interpreter results**: `/` and `%` between a negative number and an unsigned type narrower than 64 bits. With `a: i32 = -1` and `b: u32 = 7`, `a % b` was 1 instead of 3.
- **Gateway**: `/api/carbon/run` and `/api/carbon/custom` without a `function` reported success and a result of 0 although nothing had run. They now answer with an error.

## [0.4.0] - 2026-12-24

### Fixed
- **Driver kernels did not run**: the interpreter knew none of the `Carbon_*` hardware functions, and `vga_framebuffer.carbon` did not even parse. All four now run against a simulated port bus and text screen, with tests. `DriverSelfTest` returned "passed" without looking at the received byte, and `CalibrateTimerFrequency` overflowed the 16-bit divisor below 19 Hz.
- **Wrong interpreter results**: `i32 + i64` wrapped to 32 bits, a shift took the type of its right operand, `i8`/`i16`/`u8`/`u16` were not narrowed, `f32` was not rounded, any two strings were equal, `u64` compared wrongly with negative numbers, variables in inner blocks overwrote outer ones, results were cut to 6 decimals.
- **Accepted by mistake**: assignment to `let`, parameters and undeclared names, reading variables without a value, missing or extra arguments, unknown types, unknown characters and top-level text, unterminated strings and comments, duplicate functions. `--arg 12abc` was 12 and `--arg 1e5` was 1. A directory as `--file` was a successful empty program.
- **Gateway**: the benchmark crashed with a nil dereference when the Rust daemon was down. Error bodies were often invalid JSON. Snippets returning `bool`, `String` or a large `u64` failed or lost digits. The telemetry stream ended after 60 s. Kernel answers over 64 KB were lost. The shell reported success for refused commands.
- **Kernel simulation**: `SYS_KILL abc` killed process 999, `SYS_WRITE` kept only the first word, CPU time was a tenth of the real quantum. Processes, files, drivers and request lines are bounded.

### Security
- Any website could run Carbon code through a visitor's gateway: every response allowed all origins and request bodies were accepted with any content type. CORS headers are gone, `POST` needs `application/json`, foreign `Host` headers are refused on loopback, bodies are limited to 1 MiB and benchmark sizes are capped.

### Changed
- The telemetry risk score is really computed by the Carbon kernel. Before, Go computed it and the page said Rust and Carbon had.
- Invented boot messages, memory figures and "online" labels are gone. Values are measured, derived from the simulation, or labelled as simulated.
- README, page and help describe the project as the simulation it is. The section claiming `.zip()` is faster was wrong and is replaced by what the compiler does.
- `LockFreeRingBuffer` is now `TelemetryRingBuffer`: it was never shared between threads.
- `carbon-runner --server`, which did nothing, is removed. The page no longer loads fonts from Google.

### Added
- Carbon: unary `-` and `!`, `and`/`or`/`not`, `else if`, `0x`/`0b`/`_`/exponent literals, character literals, escape sequences, the full `u64` range.
- Shell commands `write`, `rm` and `reap`, CPU time in `ps`. Benchmarks report the fastest language and whether the results match.

## [0.3.0] - 2026-12-22

### Fixed
- **Carbon integer semantics** (`carbon/src/carbon_runtime.hpp`): every integer was an `int64_t` with signed-overflow undefined behaviour and declared widths ignored, so `fn MixBytes(h: u32, k: u32) -> u32` produced 64-bit garbage (`RunCryptoBenchmark` returned negative numbers and disagreed with the Go reference in `engine/rust_client.go`). Integers now carry their declared width (`i32`, `u32`, `i64`, `u64`) through parameters, `var` declarations, assignments, `as` casts and return types, with two's-complement wrapping and no UB. `RunCryptoBenchmark` now matches the Go implementation exactly.
- Integer `%` by zero, `INT64_MIN / -1`, shift counts outside `[0, width)` and out-of-range float-to-int casts are runtime errors (or defined wraps) instead of hardware traps or UB.
- `&&` and `||` short-circuit. Before, both sides were always evaluated.
- Integer comparisons are exact. Before, they went through `double`, so `9007199254740993 == 9007199254740992` was true.
- `steps_executed` was reset by every nested call and reported only the last callee's steps (41 for any `RunCryptoBenchmark`). It now counts the whole run.
- **Hostile source**: unbounded recursion overflowed the native stack (segfault). Call depth is now capped at 1000, and parser and evaluator nesting is capped (expression depth 1000, 256 nested parentheses, 128 nested blocks), so 100,000 nested parentheses or a 200,000-term chain is a parse error.
- `carbon-runner` JSON output escapes error messages, file paths, function names and string results. NaN/inf results are emitted as strings.

### Security
- **Go gateway**: it listened on all interfaces (`:8080`) with `Access-Control-Allow-Origin: *`, and `/api/carbon/custom` runs arbitrary submitted Carbon code with no time limit, so `while (true) {}` from anywhere on the network pinned a CPU forever. The gateway now binds `127.0.0.1` by default (new `-host` flag). Every `carbon-runner` invocation has a 30 s timeout (`exec.CommandContext`), and custom snippets run with `--max-steps 50000000`.

### Added
- `carbon-runner --max-steps <n>` and `CarbonInterpreter::SetMaxSteps`.
- Carbon unit tests (`carbon/tests/test_carbon.cpp`, 35 checks, run by `make test` and `make -C carbon test-unit`), plus `make -C carbon sanitize` (ASan + UBSan). Go tests for the step budget, the timeout and the u32 crypto kernel matching Go.

### Performance
- Binary operators are resolved to an opcode once per AST node, numeric literals are parsed once, environments are passed by reference instead of copying `shared_ptr`, and the clock is read once per run instead of on every call. Best of 3, Apple M-series: `RunTelemetryBatch 200000` 0.322 -> 0.196 s, `BenchmarkCppBridge 200000` 0.094 -> 0.060 s, `RunMatrixBenchmark 200000` 0.204 -> 0.162 s, `RunCryptoBenchmark 20000` 0.362 -> 0.281 s (now with correct u32 results). Float kernel results are bit-identical.

## [0.2.0] - 2026-11-27

### Added
- `SYS_WRITE` and `SYS_REAP` microkernel syscalls, `TaskScheduler::reap_zombies()`, and `VirtualFileSystem::validate_path` / `write_checked` / `remove`.
- Unit test suite in `os-kernel` verifying single-running round-robin scheduler invariants, protected PIDs `0..=4`, zombie reaping, VFS traversal rejection, and bounded JSON-escaped `dmesg` ring output.
- Multi-language GitHub Actions CI pipeline (`.github/workflows/ci.yml`) running C++ Carbon runner build, Rust `clippy -D warnings` + `cargo test`, Go `go vet` + `go test -race`, and `make test` on Ubuntu and macOS.
- Korean documentation (`README.ko.md`).

### Fixed
- Fixed `TaskScheduler::schedule_next` leaving previously scheduled processes in `ProcessState::Running` instead of transitioning them back to `Ready` and accounting CPU quantum time.
- Escaped control characters, backslashes, and quotes in all kernel JSON syscall responses.
- Fixed malformed Markdown code fence in `README.md`.

## [0.1.0] - 2026-11-05

- Initial polyglot architecture: Rust microkernel & SIMD core, C++/Carbon driver runtime, and Go PID 1 gateway.
