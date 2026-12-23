package engine

import (
	"fmt"
	"math"
	"time"
)

type LanguageMetric struct {
	Language        string  `json:"language"`
	Paradigm        string  `json:"paradigm"`
	MemoryModel     string  `json:"memory_model"`
	InteropModel    string  `json:"interop_model"`
	ElapsedNs       int64   `json:"elapsed_ns"`
	OpsPerSec       float64 `json:"ops_per_sec"`
	CalculatedValue float64 `json:"calculated_value"`
	Status          string  `json:"status"`
}

type BenchmarkTaskReport struct {
	TaskName    string                    `json:"task_name"`
	Description string                    `json:"description"`
	Iterations  int                       `json:"iterations"`
	Languages   map[string]LanguageMetric `json:"languages"`
	// ResultsMatch is true when all three languages ran and agree to 6 significant decimals.
	ResultsMatch bool   `json:"results_match"`
	Fastest      string `json:"fastest"`
	Speedup      string `json:"speedup"`
}

type PolyglotBenchmarkSuite struct {
	Timestamp     string              `json:"timestamp"`
	MatrixTask    BenchmarkTaskReport `json:"matrix_task"`
	TelemetryTask BenchmarkTaskReport `json:"telemetry_task"`
	CryptoTask    BenchmarkTaskReport `json:"crypto_task"`
	Summary       string              `json:"summary"`
}

var languageTraits = map[string]LanguageMetric{
	"Go":     {Language: "Go", Paradigm: "Compiled, garbage-collected", MemoryModel: "Concurrent mark and sweep GC", InteropModel: "In process"},
	"Rust":   {Language: "Rust", Paradigm: "Compiled, systems programming", MemoryModel: "Ownership and borrowing", InteropModel: "TCP to nexus-daemon"},
	"Carbon": {Language: "Carbon (interpreted)", Paradigm: "Tree-walking interpreter for a Carbon subset", MemoryModel: "C++ interpreter values", InteropModel: "carbon-runner process"},
}

func measured(lang string, iterations int, value float64, elapsedNs int64) LanguageMetric {
	m := languageTraits[lang]
	m.ElapsedNs = elapsedNs
	if elapsedNs > 0 { // a coarse clock can report 0, and JSON has no infinity
		m.OpsPerSec = float64(iterations) / (float64(elapsedNs) / 1e9)
	}
	m.CalculatedValue = value
	m.Status = "SUCCESS"
	return m
}

func failed(lang string, err error) LanguageMetric {
	m := languageTraits[lang]
	m.Status = fmt.Sprintf("ERROR: %v", err)
	return m
}

// conclude fills in which language was fastest and whether the results agree.
func (t *BenchmarkTaskReport) conclude() {
	var fastest, slowest LanguageMetric
	low, high := math.Inf(1), math.Inf(-1)
	ok := 0
	for _, m := range t.Languages {
		if m.Status != "SUCCESS" {
			continue
		}
		ok++
		low, high = math.Min(low, m.CalculatedValue), math.Max(high, m.CalculatedValue)
		if ok == 1 || m.ElapsedNs < fastest.ElapsedNs {
			fastest = m
		}
		if ok == 1 || m.ElapsedNs > slowest.ElapsedNs {
			slowest = m
		}
	}
	t.ResultsMatch = ok == len(languageTraits) && high-low <= 1e-6*math.Max(1, math.Abs(high))
	if ok < 2 {
		return
	}
	t.Fastest = fastest.Language
	if fastest.ElapsedNs > 0 {
		t.Speedup = fmt.Sprintf("%.1fx faster than %s", float64(slowest.ElapsedNs)/float64(fastest.ElapsedNs), slowest.Language)
	}
}

// RunPolyglotBenchmark runs each algorithm in the three languages. A language that
// cannot run is reported as such in its row; the others still count.
func RunPolyglotBenchmark(rust *RustDaemonClient, carbon *CarbonRunner, matrixIters, telemetrySamples, cryptoBlocks int) (*PolyglotBenchmarkSuite, error) {
	rustRes, rustErr := rust.RunBenchmark(matrixIters, telemetrySamples, cryptoBlocks)

	run := func(name, description string, iterations int, goValue float64, goNs int64,
		rustPart func(*RustBenchmarkResult) (float64, int64), kernel, function string) BenchmarkTaskReport {
		report := BenchmarkTaskReport{TaskName: name, Description: description, Iterations: iterations,
			Languages: map[string]LanguageMetric{"Go": measured("Go", iterations, goValue, goNs)}}
		if rustErr != nil {
			report.Languages["Rust"] = failed("Rust", rustErr)
		} else {
			value, ns := rustPart(rustRes)
			report.Languages["Rust"] = measured("Rust", iterations, value, ns)
		}
		if res, err := carbon.RunFunction(kernel, function, fmt.Sprint(iterations)); err != nil {
			report.Languages["Carbon"] = failed("Carbon", err)
		} else {
			report.Languages["Carbon"] = measured("Carbon", iterations, res.Result, res.ElapsedNs)
		}
		report.conclude()
		return report
	}

	suite := &PolyglotBenchmarkSuite{Timestamp: time.Now().UTC().Format(time.RFC3339)}

	matrixValue, matrixNs := GoRunMatrixBenchmark(matrixIters)
	suite.MatrixTask = run("4D vector dot product", "Sum of dot products of 4-element vectors", matrixIters, matrixValue, matrixNs,
		func(r *RustBenchmarkResult) (float64, int64) { return r.Matrix.Result, r.Matrix.ElapsedNs },
		"matrix_transform.carbon", "RunMatrixBenchmark")

	riskValue, riskNs := GoRunTelemetryBatch(telemetrySamples)
	suite.TelemetryTask = run("Sensor filter and thresholds", "Low-pass filter and weighted threshold excess on three signals", telemetrySamples, riskValue, riskNs,
		func(r *RustBenchmarkResult) (float64, int64) { return r.Telemetry.Risk, r.Telemetry.ElapsedNs },
		"telemetry_filter.carbon", "RunTelemetryBatch")

	hashValue, hashNs := GoRunCryptoBenchmark(cryptoBlocks)
	suite.CryptoTask = run("32-bit hash mixing", "Chained murmur-style mixing (not a cryptographic hash)", cryptoBlocks, float64(hashValue), hashNs,
		func(r *RustBenchmarkResult) (float64, int64) { return float64(r.Crypto.Hash), r.Crypto.ElapsedNs },
		"crypto_primitives.carbon", "RunCryptoBenchmark")

	matching := 0
	for _, t := range []BenchmarkTaskReport{suite.MatrixTask, suite.TelemetryTask, suite.CryptoTask} {
		if t.ResultsMatch {
			matching++
		}
	}
	suite.Summary = fmt.Sprintf("%d of 3 tasks ran in Go, Rust and Carbon with matching results. Go and Rust are compiled, Carbon is interpreted.", matching)
	return suite, nil
}
