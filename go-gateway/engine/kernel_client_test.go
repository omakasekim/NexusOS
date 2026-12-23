package engine

import (
	"bufio"
	"net"
	"strings"
	"testing"
)

// fakeKernel answers every request line with reply(line).
func fakeKernel(t *testing.T, reply func(string) string) *KernelClient {
	t.Helper()
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { ln.Close() })
	go func() {
		for {
			conn, err := ln.Accept()
			if err != nil {
				return
			}
			line, _ := bufio.NewReader(conn).ReadString('\n')
			_, _ = conn.Write([]byte(reply(strings.TrimSuffix(line, "\n")) + "\n"))
			conn.Close()
		}
	}()
	return NewKernelClient(ln.Addr().String())
}

func TestShellReportsRefusals(t *testing.T) {
	kc := fakeKernel(t, func(string) string { return `{"success":false,"error":"Cannot kill process 1"}` })
	for _, cmd := range []string{"kill 1", "spawn x", "rm /a", "cat /a", "write /a b", "insmod x"} {
		if out, err := kc.ExecuteShellCommand(cmd); err == nil {
			t.Errorf("%s: a refused call was reported as success: %q", cmd, out)
		}
	}
}

func TestWriteKeepsSpaces(t *testing.T) {
	got := ""
	kc := fakeKernel(t, func(line string) string { got = line; return `{"success":true,"path":"/tmp/a","bytes":9}` })
	out, err := kc.ExecuteShellCommand("write /tmp/a two  words")
	if err != nil || got != "SYS_WRITE /tmp/a two  words" {
		t.Fatalf("sent %q, output %q, error %v", got, out, err)
	}
	// A line break would start a second system call.
	if out, _ := kc.ExecuteShellCommand("write /tmp/a x\nSYS_KILL 5"); !strings.HasPrefix(out, "Usage") {
		t.Fatalf("line break accepted: %q", out)
	}
}

func TestLongKernelResponse(t *testing.T) {
	long := strings.Repeat("x", 200_000)
	kc := fakeKernel(t, func(string) string { return `{"success":true,"content":"` + long + `"}` })
	out, err := kc.ExecuteShellCommand("cat /tmp/big")
	if err != nil || out != long {
		t.Fatalf("got %d bytes, error %v", len(out), err)
	}
}

func TestBenchmarkWithoutRustDaemon(t *testing.T) {
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	dead := ln.Addr().String()
	ln.Close()
	suite, err := RunPolyglotBenchmark(NewRustClient(dead), NewCarbonRunner("../.."), 100, 100, 10)
	if err != nil {
		t.Fatal(err)
	}
	for _, task := range []BenchmarkTaskReport{suite.MatrixTask, suite.TelemetryTask, suite.CryptoTask} {
		if len(task.Languages) != 3 || !strings.HasPrefix(task.Languages["Rust"].Status, "ERROR") {
			t.Errorf("%s: missing Rust error row: %+v", task.TaskName, task.Languages)
		}
		if task.ResultsMatch {
			t.Errorf("%s: claims matching results without Rust", task.TaskName)
		}
		if task.Languages["Carbon"].Status != "SUCCESS" || task.Fastest == "" {
			t.Errorf("%s: %+v", task.TaskName, task)
		}
		if g, c := task.Languages["Go"].CalculatedValue, task.Languages["Carbon"].CalculatedValue; g-c > 1e-6 || c-g > 1e-6 {
			t.Errorf("%s: Go %v, Carbon %v", task.TaskName, g, c)
		}
	}
	if !strings.HasPrefix(suite.Summary, "0 of 3") {
		t.Errorf("summary: %s", suite.Summary)
	}
}

func TestCustomResultTypes(t *testing.T) {
	runner := NewCarbonRunner("../..")
	for source, want := range map[string]string{
		"fn F() -> bool { return true; }":                        "true",
		"fn F() -> u64 { return 18446744073709551615; }":         "18446744073709551615",
		"fn F() -> String { return \"a \\\"b\\\"\"; }":           `a "b"`,
		"fn F() -> f64 { return -0.1; }":                         "-0.1",
		"fn F() -> f64 { var x: f64 = 1e308; return x * 10.0; }": "inf",
	} {
		res, _, err := runner.RunCustomSource(source, "F", "")
		if err != nil || res.ResultText != want {
			t.Errorf("%s: %+v, %v", source, res, err)
		}
	}
}
