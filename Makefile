ifeq ($(OS),Windows_NT)
    EXE = .exe
else
    EXE =
endif

.PHONY: all build carbon rust kernel go run test clean

all: build

build: carbon rust kernel go

carbon:
	@echo "===> [1/4] Compiling Google Carbon Language Toolchain & Drivers..."
	@$(MAKE) -C carbon

rust:
	@echo "===> [2/4] Compiling Rust SIMD Core & Daemon..."
	@cd rust-core && cargo build --release

kernel:
	@echo "===> [3/4] Compiling NexusOS Rust Microkernel..."
	@cd os-kernel && cargo build --release

go:
	@echo "===> [4/4] Compiling Go Gateway & Userspace Init (PID 1)..."
	@cd go-gateway && go build -o bin/nexus-gateway$(EXE) .

test: build
	@echo "===> Running Carbon Tests..."
	@$(MAKE) -C carbon test-unit
	@./carbon/bin/carbon-runner$(EXE) --file carbon/kernels/matrix_transform.carbon --run RunMatrixBenchmark --arg 1000
	@echo "===> Running Rust Core Tests..."
	@cd rust-core && cargo test
	@echo "===> Running Rust Microkernel Tests..."
	@cd os-kernel && cargo test
	@echo "===> Running Go Tests..."
	@cd go-gateway && go test -v ./engine/...

run: build
ifeq ($(OS),Windows_NT)
	@powershell -ExecutionPolicy Bypass -File ./start.ps1
else
	@./start.sh
endif

clean:
	@rm -rf carbon/bin rust-core/target os-kernel/target go-gateway/bin
	@echo "Cleaned build artifacts."
