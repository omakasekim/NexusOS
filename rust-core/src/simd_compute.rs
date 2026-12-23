#![allow(dead_code)]
// Dot product and telemetry routines in Rust, written with zip iterators
use std::time::Instant;

pub struct VectorBenchmarkResult {
    pub sum: f64,
    pub elapsed_ns: u64,
    pub ops_per_sec: f64,
}

/// Indexed dot product. `len` is the smaller length, so the compiler can drop the bounds checks here too.
#[inline(always)]
pub fn vector_dot_product_indexed(a: &[f64], b: &[f64]) -> f64 {
    let len = a.len().min(b.len());
    let mut sum = 0.0;
    for i in 0..len {
        sum += a[i] * b[i];
    }
    sum
}

/// Zip-accelerated vector dot product:
/// takes min(a.len(), b.len()) once and needs no per-element bounds checks.
/// The additions stay in order: Rust never reorders float sums, so the reduction is
/// not vectorised (only the products are) and no fused multiply-add is emitted.
/// Compiled code is the same as for the indexed version.
#[inline(always)]
pub fn vector_dot_product_zip(a: &[f64], b: &[f64]) -> f64 {
    a.iter().zip(b.iter()).map(|(&x, &y)| x * y).sum()
}

/// Zip-based Euclidean distance equation: sqrt(sum((x - y)^2))
#[inline(always)]
pub fn euclidean_distance_zip(a: &[f64], b: &[f64]) -> f64 {
    a.iter()
        .zip(b.iter())
        .map(|(&x, &y)| {
            let d = x - y;
            d * d
        })
        .sum::<f64>()
        .sqrt()
}

/// Zip-based weighted polynomial equation: sum(coeff * power)
#[inline(always)]
pub fn polynomial_eval_zip(coeffs: &[f64], powers: &[f64]) -> f64 {
    coeffs.iter().zip(powers.iter()).map(|(&c, &p)| c * p).sum()
}

/// Computes high-throughput vector transformations using zip iteration
pub fn run_vector_batch(iterations: usize) -> VectorBenchmarkResult {
    let v2: [f64; 4] = [1.0, 0.5, 0.25, 0.125];

    // 1. Benchmark Zip execution
    let start_zip = Instant::now();
    let mut accumulator: f64 = 0.0;

    for i in 0..iterations {
        let v: f64 = (i as f64) * 0.001;
        let v1: [f64; 4] = [v, v * 1.5, v * 2.0, 1.0];
        accumulator += vector_dot_product_zip(&v1, &v2);
    }

    let elapsed_zip = start_zip.elapsed();
    let elapsed_ns = elapsed_zip.as_nanos() as u64;
    let ops_per_sec = if elapsed_ns > 0 {
        (iterations as f64) / (elapsed_zip.as_secs_f64())
    } else {
        0.0
    };

    VectorBenchmarkResult {
        sum: accumulator,
        elapsed_ns,
        ops_per_sec,
    }
}

/// Evaluates high-frequency sensor streams using zip-based envelope calculation
pub fn process_telemetry_stream(sample_count: usize) -> (f64, u64) {
    let start = Instant::now();
    let mut total_risk = 0.0;
    let mut prev_temp = 50.0;

    let weights: [f64; 3] = [1.5, 2.2, 3.8];
    let thresholds: [f64; 3] = [85.0, 120.0, 4.5];

    for idx in 0..sample_count {
        let raw_temp = 70.0 + ((idx % 30) as f64);
        let smoothed_temp = 0.25 * raw_temp + 0.75 * prev_temp;
        prev_temp = smoothed_temp;

        let raw_pressure = 100.0 + ((idx % 40) as f64);
        let raw_vibration = 2.0 + (((idx % 5) as f64) * 0.8);

        let current_signals: [f64; 3] = [smoothed_temp, raw_pressure, raw_vibration];

        // Zip equation: zip(current_signals, thresholds, weights) for branchless envelope calculation
        let risk: f64 = current_signals
            .iter()
            .zip(thresholds.iter())
            .zip(weights.iter())
            .map(|((&signal, &thresh), &weight)| {
                if signal > thresh {
                    (signal - thresh) * weight
                } else {
                    0.0
                }
            })
            .sum();

        total_risk += risk;
    }

    let elapsed_ns = start.elapsed().as_nanos() as u64;
    (total_risk, elapsed_ns)
}
