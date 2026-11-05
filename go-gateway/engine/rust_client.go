package engine

import (
	"bufio"
	"encoding/json"
	"fmt"
	"net"
	"strings"
	"time"
)

type RustDaemonClient struct {
	Addr    string
	Timeout time.Duration
}

type RustBenchmarkResult struct {
	Success   bool   `json:"success"`
	Engine    string `json:"engine"`
	Matrix    struct {
		Result    float64 `json:"result"`
		ElapsedNs int64   `json:"elapsed_ns"`
		OpsSec    float64 `json:"ops_sec"`
	} `json:"matrix"`
	Telemetry struct {
		Risk      float64 `json:"risk"`
		ElapsedNs int64   `json:"elapsed_ns"`
	} `json:"telemetry"`
	Crypto struct {
		Hash      uint32 `json:"hash"`
		ElapsedNs int64  `json:"elapsed_ns"`
	} `json:"crypto"`
}

type RustStatsResult struct {
	Engine        string `json:"engine"`
	Status        string `json:"status"`
	TotalRequests uint64 `json:"total_requests"`
	TotalOps      uint64 `json:"total_ops"`
	SafetyModel   string `json:"safety_model"`
}

func NewRustClient(addr string) *RustDaemonClient {
	if addr == "" {
		addr = "127.0.0.1:9091"
	}
	return &RustDaemonClient{
		Addr:    addr,
		Timeout: 3 * time.Second,
	}
}

// Ping checks if the Rust daemon is alive
func (c *RustDaemonClient) Ping() (bool, string) {
	conn, err := net.DialTimeout("tcp", c.Addr, 800*time.Millisecond)
	if err != nil {
		return false, err.Error()
	}
	defer conn.Close()

	_ = conn.SetDeadline(time.Now().Add(c.Timeout))
	fmt.Fprintf(conn, "PING\n")

	scanner := bufio.NewScanner(conn)
	if scanner.Scan() {
		return true, scanner.Text()
	}
	return false, "No response from Rust daemon"
}

// GetStats returns runtime statistics from the Rust daemon
func (c *RustDaemonClient) GetStats() (*RustStatsResult, error) {
	conn, err := net.DialTimeout("tcp", c.Addr, c.Timeout)
	if err != nil {
		return nil, err
	}
	defer conn.Close()

	_ = conn.SetDeadline(time.Now().Add(c.Timeout))
	fmt.Fprintf(conn, "STATS\n")

	scanner := bufio.NewScanner(conn)
	if scanner.Scan() {
		var stats RustStatsResult
		if err := json.Unmarshal(scanner.Bytes(), &stats); err != nil {
			return nil, err
		}
		return &stats, nil
	}
	return nil, fmt.Errorf("empty response from Rust daemon")
}

// RunBenchmark dispatches computation to the Rust daemon
func (c *RustDaemonClient) RunBenchmark(matrixIters, telemetrySamples, cryptoBlocks int) (*RustBenchmarkResult, error) {
	conn, err := net.DialTimeout("tcp", c.Addr, c.Timeout)
	if err != nil {
		return nil, err
	}
	defer conn.Close()

	_ = conn.SetDeadline(time.Now().Add(c.Timeout))
	cmd := fmt.Sprintf("BENCHMARK %d %d %d\n", matrixIters, telemetrySamples, cryptoBlocks)
	fmt.Fprintf(conn, "%s", cmd)

	scanner := bufio.NewScanner(conn)
	if scanner.Scan() {
		text := scanner.Text()
		var res RustBenchmarkResult
		if err := json.Unmarshal([]byte(text), &res); err != nil {
			return nil, fmt.Errorf("failed to parse Rust benchmark json: %w (got: %s)", err, text)
		}
		return &res, nil
	}
	return nil, fmt.Errorf("no benchmark response from Rust daemon")
}

// --- PURE GO BASELINE IMPLEMENTATIONS (Identical algorithms for fair comparison) ---

// GoZipDotProduct computes vector dot product using zipped pairwise iteration
func GoZipDotProduct(a, b []float64) float64 {
	n := len(a)
	if len(b) < n {
		n = len(b)
	}
	var sum float64
	for i := 0; i < n; i++ {
		sum += a[i] * b[i]
	}
	return sum
}

func GoRunMatrixBenchmark(iterations int) (float64, int64) {
	start := time.Now()
	var accumulator float64 = 0.0

	v2 := []float64{1.0, 0.5, 0.25, 0.125}
	v1 := make([]float64, 4)

	for i := 0; i < iterations; i++ {
		v := float64(i) * 0.001
		v1[0] = v
		v1[1] = v * 1.5
		v1[2] = v * 2.0
		v1[3] = 1.0

		// Zip equation: pairwise multiplication without separate loop overhead
		accumulator += GoZipDotProduct(v1, v2)
	}

	elapsedNs := time.Since(start).Nanoseconds()
	return accumulator, elapsedNs
}

func GoRunTelemetryBatch(sampleCount int) (float64, int64) {
	start := time.Now()
	var totalRisk float64 = 0.0
	prevTemp := 50.0

	for idx := 0; idx < sampleCount; idx++ {
		rawTemp := 70.0 + float64(idx%30)
		smoothedTemp := 0.25*rawTemp + 0.75*prevTemp
		prevTemp = smoothedTemp

		rawPressure := 100.0 + float64(idx%40)
		rawVibration := 2.0 + (float64(idx%5) * 0.8)

		var risk float64 = 0.0
		if smoothedTemp > 85.0 {
			risk += (smoothedTemp - 85.0) * 1.5
		}
		if rawPressure > 120.0 {
			risk += (rawPressure - 120.0) * 2.2
		}
		if rawVibration > 4.5 {
			risk += (rawVibration - 4.5) * 3.8
		}

		totalRisk += risk
	}

	elapsedNs := time.Since(start).Nanoseconds()
	return totalRisk, elapsedNs
}

func goMixBytes(h, k uint32) uint32 {
	kMixed := k * 3432918353
	rot1 := (kMixed << 15) | (kMixed >> 17)
	kFinal := rot1 * 461845907

	hMixed := h ^ kFinal
	rot2 := (hMixed << 13) | (hMixed >> 19)
	return (rot2 * 5) + 3864292196
}

func GoRunCryptoBenchmark(blockCount int) (uint32, int64) {
	start := time.Now()
	var acc uint32 = 2166136261

	for b := 0; b < blockCount; b++ {
		seed := acc + uint32(b)
		hash := seed
		for i := 0; i < 16; i++ {
			chunk := uint32(i)*1103515245 + 12345
			hash = goMixBytes(hash, chunk)
		}
		acc = goMixBytes(acc, hash)
	}

	elapsedNs := time.Since(start).Nanoseconds()
	return acc, elapsedNs
}

// CleanString cleans raw text
func CleanString(s string) string {
	return strings.TrimSpace(s)
}
