# NexusOS Userspace Layer (Go PID 1 Init)

The userspace orchestration daemon (`nexus_init`) runs at Ring 3 and is implemented in `go-gateway`:
- Connects to the Rust Microkernel (Ring 0) over the high-speed Syscall socket (`127.0.0.1:9092`).
- Provides the interactive TTY terminal shell (`nexus-sh`).
- Dispatches hardware requests to Google Carbon Device Drivers in Ring 1 (`vga_framebuffer`, `serial_uart`, `hardware_timer`, `block_device`).
- Serves the live web desktop and REST API on port `8080`.
