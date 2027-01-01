package engine

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"time"
)

const (
	// DefaultCarbonTimeout bounds every carbon-runner invocation so a runaway
	// kernel cannot pin a gateway request (and a CPU) forever.
	DefaultCarbonTimeout = 30 * time.Second
	// DefaultCustomMaxSteps caps interpreter steps for user-submitted snippets
	// (/api/carbon/custom). The bundled kernels at benchmark sizes stay well below it.
	DefaultCustomMaxSteps uint64 = 50_000_000
)

type CarbonRunner struct {
	BinaryPath     string
	KernelsDir     string
	Timeout        time.Duration // 0 = DefaultCarbonTimeout
	CustomMaxSteps uint64        // 0 = DefaultCustomMaxSteps
}

func (cr *CarbonRunner) runBinary(args ...string) ([]byte, error) {
	timeout := cr.Timeout
	if timeout <= 0 {
		timeout = DefaultCarbonTimeout
	}
	ctx, cancel := context.WithTimeout(context.Background(), timeout)
	defer cancel()
	out, err := exec.CommandContext(ctx, cr.BinaryPath, args...).CombinedOutput()
	if errors.Is(ctx.Err(), context.DeadlineExceeded) {
		return out, fmt.Errorf("carbon-runner timed out after %s", timeout)
	}
	return out, err
}

type CarbonExecResult struct {
	Success       bool    `json:"success"`
	Language      string  `json:"language"`
	Function      string  `json:"function"`
	Result        float64 `json:"result"`
	ElapsedNs     int64   `json:"elapsed_ns"`
	StepsExecuted uint64  `json:"steps_executed"`
	Error         string  `json:"error,omitempty"`
	// ResultText is the exact result: a u64 beyond 2^53, a bool or a String
	// does not fit into Result, which is 0 for the last two.
	ResultText string `json:"result_text"`
}

func (r *CarbonExecResult) UnmarshalJSON(data []byte) error {
	type plain CarbonExecResult
	aux := struct {
		*plain
		Result json.RawMessage `json:"result"`
	}{plain: (*plain)(r)}
	if err := json.Unmarshal(data, &aux); err != nil {
		return err
	}
	r.Result = 0
	r.ResultText = string(aux.Result)
	if len(aux.Result) > 0 && aux.Result[0] == '"' {
		return json.Unmarshal(aux.Result, &r.ResultText)
	}
	if r.ResultText == "" || r.ResultText == "true" || r.ResultText == "false" {
		return nil
	}
	return json.Unmarshal(aux.Result, &r.Result)
}

// FloatArg formats a float argument without losing precision. The decimal point
// keeps whole numbers floats.
func FloatArg(v float64) string {
	text := strconv.FormatFloat(v, 'g', -1, 64)
	if !strings.ContainsAny(text, ".eIN") {
		text += ".0"
	}
	return text
}

type CarbonASTResult struct {
	Success bool            `json:"success"`
	AST     json.RawMessage `json:"ast,omitempty"`
	Error   string          `json:"error,omitempty"`
}

func NewCarbonRunner(baseDir string) *CarbonRunner {
	binName := "carbon-runner"
	if runtime.GOOS == "windows" {
		binName = "carbon-runner.exe"
	}
	binPath := filepath.Join(baseDir, "carbon", "bin", binName)

	// Fallback check if one exists and the other doesn't
	if _, err := os.Stat(binPath); err != nil {
		altName := "carbon-runner"
		if binName == "carbon-runner" {
			altName = "carbon-runner.exe"
		}
		altPath := filepath.Join(baseDir, "carbon", "bin", altName)
		if _, errAlt := os.Stat(altPath); errAlt == nil {
			binPath = altPath
		}
	}

	kernelsDir := filepath.Join(baseDir, "carbon", "kernels")
	return &CarbonRunner{
		BinaryPath: binPath,
		KernelsDir: kernelsDir,
	}
}

// AvailableFiles returns all .carbon files in kernels dir
func (cr *CarbonRunner) AvailableFiles() ([]string, error) {
	entries, err := os.ReadDir(cr.KernelsDir)
	if err != nil {
		return nil, err
	}
	var files []string
	for _, e := range entries {
		if !e.IsDir() && strings.HasSuffix(e.Name(), ".carbon") {
			files = append(files, e.Name())
		}
	}
	return files, nil
}

// ReadFile returns raw contents of a kernel file
func (cr *CarbonRunner) ReadFile(filename string) (string, error) {
	// Sanitize filename to prevent directory traversal
	cleanName := filepath.Base(filename)
	path := filepath.Join(cr.KernelsDir, cleanName)
	bytes, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	return string(bytes), nil
}

// GetAST parses a .carbon file and returns its AST
func (cr *CarbonRunner) GetAST(filename string) (*CarbonASTResult, error) {
	cleanName := filepath.Base(filename)
	path := filepath.Join(cr.KernelsDir, cleanName)

	output, err := cr.runBinary("--file", path, "--ast")
	if err != nil {
		return nil, fmt.Errorf("carbon-runner failed: %w (output: %s)", err, string(output))
	}

	var res CarbonASTResult
	if err := json.Unmarshal(output, &res); err != nil {
		return nil, fmt.Errorf("failed to parse carbon ast json: %w (got: %s)", err, string(output))
	}
	return &res, nil
}

// runnerError prefers the message the interpreter printed over the exit status.
func runnerError(err error, output []byte) error {
	var reported struct {
		Error string `json:"error"`
	}
	if json.Unmarshal(output, &reported) == nil && reported.Error != "" {
		return errors.New(reported.Error)
	}
	return fmt.Errorf("carbon-runner failed: %w (output: %s)", err, output)
}

// errNoFunction: carbon-runner would only parse the file and report success.
var errNoFunction = errors.New("missing function name")

// RunFunction executes a function in a .carbon file
func (cr *CarbonRunner) RunFunction(filename, fnName string, fnArgs ...string) (*CarbonExecResult, error) {
	if fnName == "" {
		return nil, errNoFunction
	}
	cleanName := filepath.Base(filename)
	path := filepath.Join(cr.KernelsDir, cleanName)

	args := []string{"--file", path, "--run", fnName}
	for _, arg := range fnArgs {
		args = append(args, "--arg", arg)
	}

	output, err := cr.runBinary(args...)
	if err != nil {
		return nil, runnerError(err, output)
	}

	var res CarbonExecResult
	if err := json.Unmarshal(output, &res); err != nil {
		return nil, fmt.Errorf("failed to parse carbon execution output: %w (got: %s)", err, string(output))
	}
	return &res, nil
}

// RunCustomSource writes snippet to a temp .carbon file and executes it
func (cr *CarbonRunner) RunCustomSource(source, fnName, arg string) (*CarbonExecResult, *CarbonASTResult, error) {
	tmpFile, err := os.CreateTemp("", "polyglot_custom_*.carbon")
	if err != nil {
		return nil, nil, err
	}
	defer os.Remove(tmpFile.Name())

	_, err = tmpFile.WriteString(source)
	if closeErr := tmpFile.Close(); err == nil {
		err = closeErr
	}
	if err != nil {
		return nil, nil, err
	}

	// 1. Get AST
	astOut, err := cr.runBinary("--file", tmpFile.Name(), "--ast")
	var astRes CarbonASTResult
	if err == nil {
		_ = json.Unmarshal(astOut, &astRes)
	}

	// 2. Run function
	if fnName == "" {
		return nil, &astRes, errNoFunction
	}
	maxSteps := cr.CustomMaxSteps
	if maxSteps == 0 {
		maxSteps = DefaultCustomMaxSteps
	}
	args := []string{"--file", tmpFile.Name(), "--run", fnName, "--max-steps", fmt.Sprint(maxSteps)}
	if arg != "" {
		args = append(args, "--arg", arg)
	}

	runOut, err := cr.runBinary(args...)
	if err != nil {
		return nil, &astRes, runnerError(err, runOut)
	}

	var execRes CarbonExecResult
	if err := json.Unmarshal(runOut, &execRes); err != nil {
		return nil, &astRes, fmt.Errorf("failed to unmarshal output: %w (got: %s)", err, string(runOut))
	}

	return &execRes, &astRes, nil
}
