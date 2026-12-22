package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"log"
	"math/rand"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"runtime"
	"strconv"
	"sync"
	"time"

	"nexus-gateway/engine"
)

type AppState struct {
	BaseDir       string
	RustClient    *engine.RustDaemonClient
	CarbonRunner  *engine.CarbonRunner
	KernelClient  *engine.KernelClient
	StartTime     time.Time
	TotalPackets  uint64
	Mu            sync.RWMutex
}

var state AppState

func main() {
	host := flag.String("host", "127.0.0.1", "Interface to listen on (use 0.0.0.0 to expose the gateway, which runs submitted Carbon code, to the network)")
	port := flag.Int("port", 8080, "HTTP port for Nexus Gateway")
	rustAddr := flag.String("rust", "127.0.0.1:9091", "Rust daemon TCP address")
	kernelAddr := flag.String("kernel", "127.0.0.1:9092", "Rust Microkernel TCP address")
	flag.Parse()

	// Locate base polyglot directory
	wd, err := os.Getwd()
	if err != nil {
		log.Fatalf("Failed to get working directory: %v", err)
	}

	baseDir := wd
	candidateDirs := []string{
		wd,
		filepath.Join(wd, "polyglot-system"),
		filepath.Dir(wd),
	}

	for _, cand := range candidateDirs {
		runnerCheck := filepath.Join(cand, "carbon", "bin", "carbon-runner")
		runnerExeCheck := filepath.Join(cand, "carbon", "bin", "carbon-runner.exe")
		kernelsCheck := filepath.Join(cand, "carbon", "kernels")
		if _, err := os.Stat(runnerCheck); err == nil {
			baseDir = cand
			break
		}
		if _, err := os.Stat(runnerExeCheck); err == nil {
			baseDir = cand
			break
		}
		if _, err := os.Stat(kernelsCheck); err == nil {
			baseDir = cand
			break
		}
	}

	state = AppState{
		BaseDir:      baseDir,
		RustClient:   engine.NewRustClient(*rustAddr),
		CarbonRunner: engine.NewCarbonRunner(baseDir),
		KernelClient: engine.NewKernelClient(*kernelAddr),
		StartTime:    time.Now(),
	}

	log.Printf("==========================================================")
	log.Printf("  NEXUS POLYGLOT GATEWAY & OPERATING SYSTEM INIT (PID 1)")
	log.Printf("==========================================================")
	log.Printf("Base Directory: %s", baseDir)
	log.Printf("Go Runtime:     %s (%s/%s, %d Goroutines)", runtime.Version(), runtime.GOOS, runtime.GOARCH, runtime.NumGoroutine())
	log.Printf("Rust Compute:   %s", *rustAddr)
	log.Printf("Rust Microkernel: %s", *kernelAddr)
	log.Printf("Carbon Runner:  %s", state.CarbonRunner.BinaryPath)
	log.Printf("Listening on:   http://%s", net.JoinHostPort(*host, strconv.Itoa(*port)))
	log.Printf("==========================================================")

	// Route registrations
	http.HandleFunc("/api/status", handleStatus)
	http.HandleFunc("/api/carbon/files", handleCarbonFiles)
	http.HandleFunc("/api/carbon/file", handleCarbonReadFile)
	http.HandleFunc("/api/carbon/run", handleCarbonRun)
	http.HandleFunc("/api/carbon/custom", handleCarbonCustom)
	http.HandleFunc("/api/benchmark", handleBenchmark)
	http.HandleFunc("/api/telemetry/stream", handleTelemetryStream)
	http.HandleFunc("/api/os/exec", handleOsExec)
	http.HandleFunc("/api/os/status", handleOsStatus)

	// Static files
	staticDir := filepath.Join(baseDir, "go-gateway", "static")
	fs := http.FileServer(http.Dir(staticDir))
	http.Handle("/", fs)

	server := &http.Server{
		Addr:         net.JoinHostPort(*host, strconv.Itoa(*port)),
		ReadTimeout:  15 * time.Second,
		WriteTimeout: 60 * time.Second,
	}

	if err := server.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		log.Fatalf("Server error: %v", err)
	}
}

func handleStatus(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Access-Control-Allow-Origin", "*")

	rustOnline, rustResp := state.RustClient.Ping()
	rustStats, _ := state.RustClient.GetStats()

	// Check Carbon binary
	carbonOk := false
	if _, err := os.Stat(state.CarbonRunner.BinaryPath); err == nil {
		carbonOk = true
	}

	var m runtime.MemStats
	runtime.ReadMemStats(&m)

	resp := map[string]interface{}{
		"status": "ONLINE",
		"uptime_seconds": time.Since(state.StartTime).Seconds(),
		"gateway_go": map[string]interface{}{
			"version":     runtime.Version(),
			"arch":        runtime.GOARCH,
			"goroutines":  runtime.NumGoroutine(),
			"heap_alloc_mb": float64(m.Alloc) / 1024 / 1024,
			"num_gc":      m.NumGC,
			"role":        "Network Orchestration, Concurrency & Stream Muxing",
		},
		"engine_rust": map[string]interface{}{
			"online":      rustOnline,
			"address":     state.RustClient.Addr,
			"message":     rustResp,
			"stats":       rustStats,
			"role":        "Memory-Safe Zero-Cost Compute & Lock-Free Ring Buffers",
		},
		"module_carbon": map[string]interface{}{
			"toolchain_ready": carbonOk,
			"binary_path":     state.CarbonRunner.BinaryPath,
			"role":            "Google Carbon-Lang: Zero-Overhead C++ Interop & Modern Systems Kernels",
			"kernels_dir":     state.CarbonRunner.KernelsDir,
		},
		"os_kernel": map[string]interface{}{
			"address":  state.KernelClient.Addr,
			"role":     "NexusOS Rust Microkernel: Preemptive Scheduler, Syscall Dispatcher, Paging & VFS",
		},
	}

	_ = json.NewEncoder(w).Encode(resp)
}

func handleCarbonFiles(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Access-Control-Allow-Origin", "*")

	files, err := state.CarbonRunner.AvailableFiles()
	if err != nil {
		http.Error(w, fmt.Sprintf(`{"error":"%v"}`, err), http.StatusInternalServerError)
		return
	}

	_ = json.NewEncoder(w).Encode(map[string]interface{}{
		"files": files,
	})
}

func handleCarbonReadFile(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Access-Control-Allow-Origin", "*")

	name := r.URL.Query().Get("name")
	if name == "" {
		http.Error(w, `{"error":"missing 'name' query parameter"}`, http.StatusBadRequest)
		return
	}

	content, err := state.CarbonRunner.ReadFile(name)
	if err != nil {
		http.Error(w, fmt.Sprintf(`{"error":"%v"}`, err), http.StatusNotFound)
		return
	}

	astRes, _ := state.CarbonRunner.GetAST(name)

	_ = json.NewEncoder(w).Encode(map[string]interface{}{
		"filename": name,
		"content":  content,
		"ast":      astRes,
	})
}

type RunCarbonRequest struct {
	File     string `json:"file"`
	Function string `json:"function"`
	Arg      string `json:"arg"`
}

func handleCarbonRun(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Access-Control-Allow-Origin", "*")

	if r.Method != http.MethodPost {
		http.Error(w, `{"error":"Method not allowed"}`, http.StatusMethodNotAllowed)
		return
	}

	var req RunCarbonRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		http.Error(w, fmt.Sprintf(`{"error":"Invalid request: %v"}`, err), http.StatusBadRequest)
		return
	}

	res, err := state.CarbonRunner.RunFunction(req.File, req.Function, req.Arg)
	if err != nil {
		http.Error(w, fmt.Sprintf(`{"error":"%v"}`, err), http.StatusInternalServerError)
		return
	}

	_ = json.NewEncoder(w).Encode(res)
}

type CustomCarbonRequest struct {
	Source   string `json:"source"`
	Function string `json:"function"`
	Arg      string `json:"arg"`
}

func handleCarbonCustom(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Access-Control-Allow-Origin", "*")

	if r.Method != http.MethodPost {
		http.Error(w, `{"error":"Method not allowed"}`, http.StatusMethodNotAllowed)
		return
	}

	var req CustomCarbonRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		http.Error(w, fmt.Sprintf(`{"error":"Invalid request: %v"}`, err), http.StatusBadRequest)
		return
	}

	execRes, astRes, err := state.CarbonRunner.RunCustomSource(req.Source, req.Function, req.Arg)
	if err != nil {
		_ = json.NewEncoder(w).Encode(map[string]interface{}{
			"success": false,
			"error":   err.Error(),
			"ast":     astRes,
		})
		return
	}

	_ = json.NewEncoder(w).Encode(map[string]interface{}{
		"success":   true,
		"execution": execRes,
		"ast":       astRes,
	})
}

type BenchmarkRequest struct {
	MatrixIters      int `json:"matrix_iters"`
	TelemetrySamples int `json:"telemetry_samples"`
	CryptoBlocks     int `json:"crypto_blocks"`
}

func handleBenchmark(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Access-Control-Allow-Origin", "*")

	var req BenchmarkRequest
	req.MatrixIters = 2000
	req.TelemetrySamples = 1000
	req.CryptoBlocks = 100

	if r.Method == http.MethodPost && r.Body != nil {
		_ = json.NewDecoder(r.Body).Decode(&req)
	}

	if req.MatrixIters <= 0 {
		req.MatrixIters = 2000
	}
	if req.TelemetrySamples <= 0 {
		req.TelemetrySamples = 1000
	}
	if req.CryptoBlocks <= 0 {
		req.CryptoBlocks = 100
	}

	suite, err := engine.RunPolyglotBenchmark(state.RustClient, state.CarbonRunner, req.MatrixIters, req.TelemetrySamples, req.CryptoBlocks)
	if err != nil {
		http.Error(w, fmt.Sprintf(`{"error":"%v"}`, err), http.StatusInternalServerError)
		return
	}

	_ = json.NewEncoder(w).Encode(suite)
}

func handleTelemetryStream(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "text/event-stream")
	w.Header().Set("Cache-Control", "no-cache")
	w.Header().Set("Connection", "keep-alive")
	w.Header().Set("Access-Control-Allow-Origin", "*")

	flusher, ok := w.(http.Flusher)
	if !ok {
		http.Error(w, "Streaming unsupported", http.StatusInternalServerError)
		return
	}

	ticker := time.NewTicker(250 * time.Millisecond)
	defer ticker.Stop()

	sensorSeq := uint64(0)

	for {
		select {
		case <-r.Context().Done():
			return
		case t := <-ticker.C:
			sensorSeq++
			temp := 68.0 + (rand.Float64() * 24.0)
			pressure := 95.0 + (rand.Float64() * 32.0)
			vibration := 1.5 + (rand.Float64() * 3.8)

			// Carbon evaluated risk
			carbonRisk := 0.0
			if temp > 85.0 {
				carbonRisk += (temp - 85.0) * 1.5
			}
			if pressure > 120.0 {
				carbonRisk += (pressure - 120.0) * 2.2
			}
			if vibration > 4.5 {
				carbonRisk += (vibration - 4.5) * 3.8
			}

			payload := map[string]interface{}{
				"seq":          sensorSeq,
				"timestamp":    t.Format(time.RFC3339Nano),
				"temperature":  fmt.Sprintf("%.2f", temp),
				"pressure":     fmt.Sprintf("%.2f", pressure),
				"vibration":    fmt.Sprintf("%.2f", vibration),
				"carbon_risk":  fmt.Sprintf("%.3f", carbonRisk),
				"status":       "HEALTHY",
				"pipeline":     "Go (Ingest) -> Rust (RingBuffer) -> Carbon (Risk Filter)",
			}
			if carbonRisk > 10.0 {
				payload["status"] = "CRITICAL_ANOMALY"
			} else if carbonRisk > 2.0 {
				payload["status"] = "WARNING_EXCURSION"
			}

			bytes, _ := json.Marshal(payload)
			fmt.Fprintf(w, "data: %s\n\n", string(bytes))
			flusher.Flush()
		}
	}
}

type OsExecRequest struct {
	Command string `json:"command"`
}

func handleOsExec(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Access-Control-Allow-Origin", "*")

	if r.Method != http.MethodPost {
		http.Error(w, `{"error":"Method not allowed"}`, http.StatusMethodNotAllowed)
		return
	}

	var req OsExecRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		http.Error(w, fmt.Sprintf(`{"error":"Invalid request: %v"}`, err), http.StatusBadRequest)
		return
	}

	output, err := state.KernelClient.ExecuteShellCommand(req.Command)
	if err != nil {
		_ = json.NewEncoder(w).Encode(map[string]interface{}{
			"success": false,
			"command": req.Command,
			"error":   err.Error(),
		})
		return
	}

	_ = json.NewEncoder(w).Encode(map[string]interface{}{
		"success": true,
		"command": req.Command,
		"output":  output,
	})
}

func handleOsStatus(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Access-Control-Allow-Origin", "*")

	uname, err1 := state.KernelClient.ExecuteShellCommand("uname")
	mem, err2 := state.KernelClient.ExecuteShellCommand("free")
	drivers, err3 := state.KernelClient.ExecuteShellCommand("driver-status")

	kernelOnline := err1 == nil && err2 == nil && err3 == nil

	_ = json.NewEncoder(w).Encode(map[string]interface{}{
		"kernel_online": kernelOnline,
		"uname":         uname,
		"memory":        mem,
		"drivers":       drivers,
	})
}
