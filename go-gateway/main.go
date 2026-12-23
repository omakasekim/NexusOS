package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"log"
	"math/rand"
	"mime"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"time"

	"nexus-gateway/engine"
)

type AppState struct {
	BaseDir      string
	RustClient   *engine.RustDaemonClient
	CarbonRunner *engine.CarbonRunner
	KernelClient *engine.KernelClient
	StartTime    time.Time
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
	log.Printf("  NEXUS POLYGLOT GATEWAY")
	log.Printf("==========================================================")
	log.Printf("Base Directory: %s", baseDir)
	log.Printf("Go Runtime:     %s (%s/%s, %d Goroutines)", runtime.Version(), runtime.GOOS, runtime.GOARCH, runtime.NumGoroutine())
	log.Printf("Rust Compute:   %s", *rustAddr)
	log.Printf("Rust Microkernel: %s", *kernelAddr)
	log.Printf("Carbon Runner:  %s", state.CarbonRunner.BinaryPath)
	log.Printf("Listening on:   http://%s", net.JoinHostPort(*host, strconv.Itoa(*port)))
	log.Printf("==========================================================")

	handler := newHandler(filepath.Join(baseDir, "go-gateway", "static"))
	if isLoopback(*host) {
		handler = loopbackHostOnly(handler)
	}

	server := &http.Server{
		Addr:         net.JoinHostPort(*host, strconv.Itoa(*port)),
		Handler:      handler,
		ReadTimeout:  15 * time.Second,
		WriteTimeout: 60 * time.Second,
	}

	if err := server.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		log.Fatalf("Server error: %v", err)
	}
}

func newHandler(staticDir string) http.Handler {
	mux := http.NewServeMux()
	mux.HandleFunc("/api/status", handleStatus)
	mux.HandleFunc("/api/carbon/files", handleCarbonFiles)
	mux.HandleFunc("/api/carbon/file", handleCarbonReadFile)
	mux.HandleFunc("/api/carbon/run", handleCarbonRun)
	mux.HandleFunc("/api/carbon/custom", handleCarbonCustom)
	mux.HandleFunc("/api/benchmark", handleBenchmark)
	mux.HandleFunc("/api/telemetry/stream", handleTelemetryStream)
	mux.HandleFunc("/api/os/exec", handleOsExec)
	mux.HandleFunc("/api/os/status", handleOsStatus)

	// Static files
	mux.Handle("/", http.FileServer(http.Dir(staticDir)))
	return mux
}

// maxBodyBytes bounds a request body; Carbon snippets are far smaller.
const maxBodyBytes = 1 << 20

func writeError(w http.ResponseWriter, status int, msg string) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(map[string]string{"error": msg})
}

// readJSON accepts only POST with a JSON content type. Browsers cannot send that
// across origins without a preflight, which this server never grants, so other
// websites cannot run code here.
func readJSON(w http.ResponseWriter, r *http.Request, dst interface{}) bool {
	if r.Method != http.MethodPost {
		w.Header().Set("Allow", http.MethodPost)
		writeError(w, http.StatusMethodNotAllowed, "Method not allowed")
		return false
	}
	if mt, _, err := mime.ParseMediaType(r.Header.Get("Content-Type")); err != nil || mt != "application/json" {
		writeError(w, http.StatusUnsupportedMediaType, "Content-Type must be application/json")
		return false
	}
	if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, maxBodyBytes)).Decode(dst); err != nil {
		writeError(w, http.StatusBadRequest, "Invalid request: "+err.Error())
		return false
	}
	return true
}

// loopbackHostOnly rejects requests that reach a loopback listener under a foreign
// host name (DNS rebinding).
func loopbackHostOnly(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		host := r.Host
		if h, _, err := net.SplitHostPort(host); err == nil {
			host = h
		}
		host = strings.Trim(host, "[]")
		if ip := net.ParseIP(host); !strings.EqualFold(host, "localhost") && (ip == nil || !ip.IsLoopback()) {
			writeError(w, http.StatusForbidden, "Unexpected Host header")
			return
		}
		next.ServeHTTP(w, r)
	})
}

func isLoopback(host string) bool {
	ip := net.ParseIP(host)
	return strings.EqualFold(host, "localhost") || (ip != nil && ip.IsLoopback())
}

func handleStatus(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")

	rustOnline, rustResp := state.RustClient.Ping()
	rustStats, _ := state.RustClient.GetStats()

	// Check Carbon binary
	carbonOk := false
	if _, err := os.Stat(state.CarbonRunner.BinaryPath); err == nil {
		carbonOk = true
	}

	_, kernelErr := state.KernelClient.CallSyscall("SYS_UNAME")

	var m runtime.MemStats
	runtime.ReadMemStats(&m)

	resp := map[string]interface{}{
		"status":         "ONLINE",
		"uptime_seconds": time.Since(state.StartTime).Seconds(),
		"gateway_go": map[string]interface{}{
			"version":       runtime.Version(),
			"arch":          runtime.GOARCH,
			"goroutines":    runtime.NumGoroutine(),
			"heap_alloc_mb": float64(m.Alloc) / 1024 / 1024,
			"num_gc":        m.NumGC,
			"role":          "HTTP gateway, shell and telemetry stream",
		},
		"engine_rust": map[string]interface{}{
			"online":  rustOnline,
			"address": state.RustClient.Addr,
			"message": rustResp,
			"stats":   rustStats,
			"role":    "Compute daemon for the benchmarks",
		},
		"module_carbon": map[string]interface{}{
			"toolchain_ready": carbonOk,
			"binary_path":     state.CarbonRunner.BinaryPath,
			"role":            "Interpreter for a subset of the Carbon language, written in C++",
			"kernels_dir":     state.CarbonRunner.KernelsDir,
		},
		"os_kernel": map[string]interface{}{
			"online":  kernelErr == nil,
			"address": state.KernelClient.Addr,
			"role":    "Kernel simulation: process table, scheduler model and in-memory file system",
		},
	}

	_ = json.NewEncoder(w).Encode(resp)
}

func handleCarbonFiles(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")

	files, err := state.CarbonRunner.AvailableFiles()
	if err != nil {
		writeError(w, http.StatusInternalServerError, err.Error())
		return
	}

	_ = json.NewEncoder(w).Encode(map[string]interface{}{
		"files": files,
	})
}

func handleCarbonReadFile(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")

	name := r.URL.Query().Get("name")
	if name == "" {
		writeError(w, http.StatusBadRequest, "missing 'name' query parameter")
		return
	}

	content, err := state.CarbonRunner.ReadFile(name)
	if err != nil {
		writeError(w, http.StatusNotFound, err.Error())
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

	var req RunCarbonRequest
	if !readJSON(w, r, &req) {
		return
	}

	var args []string
	if req.Arg != "" {
		args = append(args, req.Arg)
	}
	res, err := state.CarbonRunner.RunFunction(req.File, req.Function, args...)
	if err != nil {
		writeError(w, http.StatusInternalServerError, err.Error())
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

	var req CustomCarbonRequest
	if !readJSON(w, r, &req) {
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

// Upper sizes of one benchmark request: a few seconds in the Carbon interpreter.
const (
	maxMatrixIters      = 1_000_000
	maxTelemetrySamples = 1_000_000
	maxCryptoBlocks     = 50_000
)

func handleBenchmark(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")

	req := BenchmarkRequest{MatrixIters: 2000, TelemetrySamples: 1000, CryptoBlocks: 100}
	if !readJSON(w, r, &req) {
		return
	}
	for _, size := range []struct{ got, max int }{
		{req.MatrixIters, maxMatrixIters}, {req.TelemetrySamples, maxTelemetrySamples}, {req.CryptoBlocks, maxCryptoBlocks},
	} {
		if size.got < 1 || size.got > size.max {
			writeError(w, http.StatusBadRequest, fmt.Sprintf(
				"sizes must be at least 1 and at most matrix_iters %d, telemetry_samples %d, crypto_blocks %d",
				maxMatrixIters, maxTelemetrySamples, maxCryptoBlocks))
			return
		}
	}

	suite, err := engine.RunPolyglotBenchmark(state.RustClient, state.CarbonRunner, req.MatrixIters, req.TelemetrySamples, req.CryptoBlocks)
	if err != nil {
		writeError(w, http.StatusInternalServerError, err.Error())
		return
	}

	_ = json.NewEncoder(w).Encode(suite)
}

func handleTelemetryStream(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "text/event-stream")
	w.Header().Set("Cache-Control", "no-cache")
	w.Header().Set("Connection", "keep-alive")

	flusher, ok := w.(http.Flusher)
	if !ok {
		http.Error(w, "Streaming unsupported", http.StatusInternalServerError)
		return
	}

	// The server's write timeout would cut the stream off after a minute.
	_ = http.NewResponseController(w).SetWriteDeadline(time.Time{})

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

			payload := map[string]interface{}{
				"seq":         sensorSeq,
				"timestamp":   t.Format(time.RFC3339Nano),
				"simulated":   true,
				"temperature": fmt.Sprintf("%.2f", temp),
				"pressure":    fmt.Sprintf("%.2f", pressure),
				"vibration":   fmt.Sprintf("%.2f", vibration),
				"pipeline":    "Go (random sensor values) -> Carbon (risk filter)",
			}
			// The Carbon kernel computes the risk. Without it there is no score.
			res, err := state.CarbonRunner.RunFunction("telemetry_filter.carbon", "EvaluateTelemetryEnvelope",
				engine.FloatArg(temp), engine.FloatArg(pressure), engine.FloatArg(vibration))
			switch {
			case err != nil:
				payload["status"] = "RISK_UNAVAILABLE"
				payload["error"] = err.Error()
			case res.Result > 10.0:
				payload["status"] = "CRITICAL_ANOMALY"
			case res.Result > 2.0:
				payload["status"] = "WARNING_EXCURSION"
			default:
				payload["status"] = "HEALTHY"
			}
			if err == nil {
				payload["carbon_risk"] = fmt.Sprintf("%.3f", res.Result)
			}

			bytes, _ := json.Marshal(payload)
			if _, err := fmt.Fprintf(w, "data: %s\n\n", bytes); err != nil {
				return
			}
			flusher.Flush()
		}
	}
}

type OsExecRequest struct {
	Command string `json:"command"`
}

func handleOsExec(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")

	var req OsExecRequest
	if !readJSON(w, r, &req) {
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
