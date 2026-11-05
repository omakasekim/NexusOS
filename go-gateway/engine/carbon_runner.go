package engine

import (
	"encoding/json"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
)

type CarbonRunner struct {
	BinaryPath string
	KernelsDir string
}

type CarbonExecResult struct {
	Success       bool    `json:"success"`
	Language      string  `json:"language"`
	Function      string  `json:"function"`
	Result        float64 `json:"result"`
	ElapsedNs     int64   `json:"elapsed_ns"`
	StepsExecuted uint64  `json:"steps_executed"`
	Error         string  `json:"error,omitempty"`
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

	cmd := exec.Command(cr.BinaryPath, "--file", path, "--ast")
	output, err := cmd.CombinedOutput()
	if err != nil {
		return nil, fmt.Errorf("carbon-runner failed: %w (output: %s)", err, string(output))
	}

	var res CarbonASTResult
	if err := json.Unmarshal(output, &res); err != nil {
		return nil, fmt.Errorf("failed to parse carbon ast json: %w (got: %s)", err, string(output))
	}
	return &res, nil
}

// RunFunction executes a function in a .carbon file
func (cr *CarbonRunner) RunFunction(filename, fnName string, arg string) (*CarbonExecResult, error) {
	cleanName := filepath.Base(filename)
	path := filepath.Join(cr.KernelsDir, cleanName)

	args := []string{"--file", path, "--run", fnName}
	if arg != "" {
		args = append(args, "--arg", arg)
	}

	cmd := exec.Command(cr.BinaryPath, args...)
	output, err := cmd.CombinedOutput()
	if err != nil {
		return nil, fmt.Errorf("carbon-runner execution failed: %w (output: %s)", err, string(output))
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

	if _, err := tmpFile.WriteString(source); err != nil {
		return nil, nil, err
	}
	tmpFile.Close()

	// 1. Get AST
	astCmd := exec.Command(cr.BinaryPath, "--file", tmpFile.Name(), "--ast")
	astOut, err := astCmd.CombinedOutput()
	var astRes CarbonASTResult
	if err == nil {
		_ = json.Unmarshal(astOut, &astRes)
	}

	// 2. Run function
	args := []string{"--file", tmpFile.Name(), "--run", fnName}
	if arg != "" {
		args = append(args, "--arg", arg)
	}

	runCmd := exec.Command(cr.BinaryPath, args...)
	runOut, err := runCmd.CombinedOutput()
	if err != nil {
		return nil, &astRes, fmt.Errorf("carbon execution failed: %w (output: %s)", err, string(runOut))
	}

	var execRes CarbonExecResult
	if err := json.Unmarshal(runOut, &execRes); err != nil {
		return nil, &astRes, fmt.Errorf("failed to unmarshal output: %w (got: %s)", err, string(runOut))
	}

	return &execRes, &astRes, nil
}
