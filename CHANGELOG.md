# Changelog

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
