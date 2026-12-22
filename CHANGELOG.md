# Changelog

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
