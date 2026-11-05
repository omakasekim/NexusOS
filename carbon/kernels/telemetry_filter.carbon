// Google Carbon Language: Real-time Telemetry & Signal Anomaly Filter
// File: telemetry_filter.carbon
package Polyglot.Telemetry api;

import Cpp library "polyglot_bridge.h";

// Discriminated union / choice for state classification
choice AnomalyStatus {
  Nominal,
  ElevatedRisk(f64),
  CriticalExcursion(i32)
}

// Low-pass filter smoothing sensor noise
fn SmoothSignal(current: f64, previous: f64, alpha: f64) -> f64 {
  return Cpp.Cpp_ApplyLowPassFilter(current, previous, alpha);
}

// Evaluates 3-axis telemetry against safety envelopes
fn EvaluateTelemetryEnvelope(temperature: f64, pressure: f64, vibration: f64) -> f64 {
  var risk_score: f64 = 0.0;

  // Temperature threshold check (Kelvin/Celsius)
  if (temperature > 85.0) {
    risk_score += (temperature - 85.0) * 1.5;
  }

  // Pressure check (bar)
  if (pressure > 120.0) {
    risk_score += (pressure - 120.0) * 2.2;
  }

  // Vibration check (g-force)
  if (vibration > 4.5) {
    risk_score += (vibration - 4.5) * 3.8;
  }

  return risk_score;
}

// Main execution batch filter
fn RunTelemetryBatch(sample_count: i32) -> f64 {
  var total_risk: f64 = 0.0;
  var idx: i32 = 0;
  var prev_val: f64 = 50.0;

  while (idx < sample_count) {
    var raw_temp: f64 = 70.0 + ((idx % 30) as f64);
    var smoothed_temp: f64 = SmoothSignal(raw_temp, prev_val, 0.25);
    prev_val = smoothed_temp;

    var raw_pressure: f64 = 100.0 + ((idx % 40) as f64);
    var raw_vibration: f64 = 2.0 + (((idx % 5) as f64) * 0.8);

    total_risk += EvaluateTelemetryEnvelope(smoothed_temp, raw_pressure, raw_vibration);
    idx += 1;
  }

  return total_risk;
}
