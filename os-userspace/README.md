# NexusOS userspace

The userspace part of the simulation is implemented in `go-gateway`:
- It sends system calls to the Rust kernel simulation as text lines over TCP (`127.0.0.1:9092`).
- It provides the shell (`nexus-sh`) and serves the web page and REST API on port `8080`.
- It runs Carbon kernels through `carbon-runner`.
