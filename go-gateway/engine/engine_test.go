package engine

import (
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func TestGoBaselineAlgorithms(t *testing.T) {
	// 1. Matrix Dot Product
	sum, elapsed := GoRunMatrixBenchmark(1000)
	if sum <= 0 {
		t.Fatalf("Expected positive matrix sum, got %f", sum)
	}
	if elapsed <= 0 {
		t.Fatalf("Expected positive elapsed time, got %d ns", elapsed)
	}

	// 2. Telemetry Batch
	risk, tElapsed := GoRunTelemetryBatch(500)
	if risk <= 0 {
		t.Fatalf("Expected positive telemetry risk, got %f", risk)
	}
	if tElapsed <= 0 {
		t.Fatalf("Expected positive elapsed time, got %d ns", tElapsed)
	}

	// 3. Crypto Benchmark
	hash, cElapsed := GoRunCryptoBenchmark(50)
	if hash == 0 {
		t.Fatalf("Expected non-zero hash, got %d", hash)
	}
	if cElapsed <= 0 {
		t.Fatalf("Expected positive elapsed time, got %d ns", cElapsed)
	}
}

func TestCarbonRunnerIntegration(t *testing.T) {
	baseDir := filepath.Join("..", "..")
	runner := NewCarbonRunner(baseDir)

	files, err := runner.AvailableFiles()
	if err != nil {
		t.Fatalf("Failed to list carbon files: %v", err)
	}
	if len(files) == 0 {
		t.Fatalf("Expected at least one .carbon file in kernels directory")
	}

	// Test Matrix execution
	res, err := runner.RunFunction("matrix_transform.carbon", "RunMatrixBenchmark", "500")
	if err != nil {
		t.Fatalf("Failed to run Carbon function: %v", err)
	}
	if !res.Success {
		t.Fatalf("Carbon function execution failed: %s", res.Error)
	}
	if res.Result <= 0 {
		t.Fatalf("Expected positive result from Carbon RunMatrixBenchmark, got %f", res.Result)
	}
}

func TestCarbonCustomSourceIsBounded(t *testing.T) {
	runner := NewCarbonRunner(filepath.Join("..", ".."))
	runner.CustomMaxSteps = 200_000
	runner.Timeout = 20 * time.Second

	spin := "fn Spin() -> i64 { var i: i64 = 0; while (true) { i += 1; } return i; }"
	start := time.Now()
	_, _, err := runner.RunCustomSource(spin, "Spin", "")
	if err == nil {
		t.Fatalf("expected an infinite loop to be stopped")
	}
	if !strings.Contains(err.Error(), "step limit") {
		t.Fatalf("expected step-limit error, got: %v", err)
	}
	if time.Since(start) > 10*time.Second {
		t.Fatalf("custom source ran for %s", time.Since(start))
	}

	// Unbounded recursion is an interpreter error, not a crashed runner.
	_, _, err = runner.RunCustomSource("fn R(n: i64) -> i64 { return R(n + 1); }", "R", "0")
	if err == nil || !strings.Contains(err.Error(), "call depth") {
		t.Fatalf("expected call-depth error, got: %v", err)
	}
}

func TestCarbonRunnerTimeout(t *testing.T) {
	runner := NewCarbonRunner(filepath.Join("..", ".."))
	runner.CustomMaxSteps = 1 << 62
	runner.Timeout = 500 * time.Millisecond
	start := time.Now()
	_, _, err := runner.RunCustomSource("fn Spin() -> i64 { while (true) { } return 0; }", "Spin", "")
	if err == nil || !strings.Contains(err.Error(), "timed out") {
		t.Fatalf("expected timeout error, got: %v", err)
	}
	if time.Since(start) > 5*time.Second {
		t.Fatalf("timeout not enforced: %s", time.Since(start))
	}
}

func TestCarbonCryptoKernelUsesU32Arithmetic(t *testing.T) {
	runner := NewCarbonRunner(filepath.Join("..", ".."))
	res, err := runner.RunFunction("crypto_primitives.carbon", "RunCryptoBenchmark", "50")
	if err != nil {
		t.Fatalf("run failed: %v", err)
	}
	hash, _ := GoRunCryptoBenchmark(50)
	if uint64(res.Result) != uint64(hash) {
		t.Fatalf("Carbon u32 kernel = %v, Go reference = %d", res.Result, hash)
	}
}
