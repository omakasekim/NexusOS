package main

import (
	"bufio"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"nexus-gateway/engine"
)

func testHandler(t *testing.T) http.Handler {
	t.Helper()
	state = AppState{
		RustClient:   engine.NewRustClient("127.0.0.1:1"),
		KernelClient: engine.NewKernelClient("127.0.0.1:1"),
		CarbonRunner: engine.NewCarbonRunner(".."),
		StartTime:    time.Now(),
	}
	return loopbackHostOnly(newHandler("static"))
}

func do(h http.Handler, method, target, contentType, body string) *httptest.ResponseRecorder {
	req := httptest.NewRequest(method, "http://localhost"+target, strings.NewReader(body))
	if contentType != "" {
		req.Header.Set("Content-Type", contentType)
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	return rec
}

const snippet = `{"source":"fn F() -> i32 { return 7; }","function":"F"}`

func TestOtherSitesCannotRunCode(t *testing.T) {
	h := testHandler(t)
	// What a form or a no-cors fetch on another site is able to send.
	for _, ct := range []string{"", "text/plain", "application/x-www-form-urlencoded"} {
		if rec := do(h, "POST", "/api/carbon/custom", ct, snippet); rec.Code != http.StatusUnsupportedMediaType {
			t.Errorf("content type %q: status %d, %s", ct, rec.Code, rec.Body)
		}
	}
	rec := do(h, "POST", "/api/carbon/custom", "application/json; charset=utf-8", snippet)
	if rec.Code != http.StatusOK || !strings.Contains(rec.Body.String(), `"result":7`) {
		t.Errorf("own page: %d %s", rec.Code, rec.Body)
	}
	if got := rec.Header().Get("Access-Control-Allow-Origin"); got != "" {
		t.Errorf("response is readable by other sites: %q", got)
	}
	req := httptest.NewRequest("GET", "http://rebound.example:8080/api/carbon/files", nil)
	out := httptest.NewRecorder()
	h.ServeHTTP(out, req)
	if out.Code != http.StatusForbidden {
		t.Errorf("foreign Host header: %d", out.Code)
	}
}

func TestErrorsAreValidJSON(t *testing.T) {
	h := testHandler(t)
	for _, rec := range []*httptest.ResponseRecorder{
		do(h, "GET", `/api/carbon/file?name=a"b.carbon`, "", ""),
		do(h, "GET", "/api/carbon/file", "", ""),
		do(h, "GET", "/api/benchmark", "", ""),
		do(h, "POST", "/api/carbon/run", "application/json", `{"file": "x" "y"}`),
		do(h, "POST", "/api/carbon/run", "application/json", `{"file":"interop_demo.carbon","function":"No\"pe"}`),
		do(h, "POST", "/api/benchmark", "application/json", `{"matrix_iters":1000000000000}`),
		do(h, "POST", "/api/carbon/custom", "application/json", `{"source":"`+strings.Repeat("x", 2<<20)+`"}`),
	} {
		var body struct {
			Error string `json:"error"`
		}
		if err := json.Unmarshal(rec.Body.Bytes(), &body); err != nil || body.Error == "" || rec.Code < 400 {
			t.Errorf("status %d, body %.200s, %v", rec.Code, rec.Body, err)
		}
		if ct := rec.Header().Get("Content-Type"); ct != "application/json" {
			t.Errorf("content type %q", ct)
		}
	}
}

func readEvent(t *testing.T, h http.Handler) map[string]interface{} {
	t.Helper()
	srv := httptest.NewServer(h)
	defer srv.Close()
	resp, err := http.Get(srv.URL + "/api/telemetry/stream")
	if err != nil {
		t.Fatal(err)
	}
	defer resp.Body.Close()
	line, err := bufio.NewReader(resp.Body).ReadString('\n')
	if err != nil {
		t.Fatal(err)
	}
	var event map[string]interface{}
	if err := json.Unmarshal([]byte(strings.TrimPrefix(line, "data: ")), &event); err != nil {
		t.Fatal(err)
	}
	return event
}

func TestTelemetryRiskComesFromCarbon(t *testing.T) {
	h := testHandler(t)
	event := readEvent(t, h)
	if event["carbon_risk"] == nil || event["simulated"] != true {
		t.Errorf("event: %v", event)
	}
	if strings.Contains(event["pipeline"].(string), "Rust") {
		t.Errorf("Rust takes no part in the stream: %v", event["pipeline"])
	}
	// Without the interpreter there must be no score at all.
	state.CarbonRunner.BinaryPath = filepath.Join(t.TempDir(), "missing")
	event = readEvent(t, h)
	if event["carbon_risk"] != nil || event["status"] != "RISK_UNAVAILABLE" {
		t.Errorf("event without carbon-runner: %v", event)
	}
}

// Without a name the interpreter only parses the file, which is not a run.
func TestARunNeedsAFunctionName(t *testing.T) {
	h := testHandler(t)
	for target, body := range map[string]string{
		"/api/carbon/custom": `{"source":"fn F() -> i32 { return 7; }"}`,
		"/api/carbon/run":    `{"file":"matrix_transform.carbon"}`,
	} {
		rec := do(h, "POST", target, "application/json", body)
		var res struct {
			Success bool   `json:"success"`
			Error   string `json:"error"`
		}
		if err := json.Unmarshal(rec.Body.Bytes(), &res); err != nil {
			t.Fatalf("%s: %v in %s", target, err, rec.Body)
		}
		if res.Success || !strings.Contains(res.Error, "function name") {
			t.Errorf("%s: %d %s", target, rec.Code, rec.Body)
		}
	}
}
