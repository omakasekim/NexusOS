package engine

import (
	"path/filepath"
	"testing"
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
