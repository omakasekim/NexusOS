pub mod simd_compute;
pub mod ring_buffer;
pub mod crypto_ledger;

use std::os::raw::c_char;

static VERSION_STR: &[u8] = b"NexusCore-Rust-1.0.0-Polyglot\0";

#[no_mangle]
pub extern "C" fn nexus_rust_version() -> *const c_char {
    VERSION_STR.as_ptr() as *const c_char
}

#[no_mangle]
pub extern "C" fn nexus_rust_simd_dot(iterations: u64) -> f64 {
    let res = simd_compute::run_vector_batch(iterations as usize);
    res.sum
}

#[no_mangle]
pub extern "C" fn nexus_rust_telemetry_risk(sample_count: u64) -> f64 {
    let (risk, _) = simd_compute::process_telemetry_stream(sample_count as usize);
    risk
}

#[no_mangle]
pub extern "C" fn nexus_rust_crypto_blocks(block_count: u64) -> u32 {
    let (acc, _, _) = crypto_ledger::run_crypto_benchmark(block_count as usize);
    acc
}

#[repr(C)]
pub struct RustBenchmarkStats {
    pub matrix_sum: f64,
    pub matrix_elapsed_ns: u64,
    pub telemetry_risk: f64,
    pub telemetry_elapsed_ns: u64,
    pub crypto_hash: u32,
    pub crypto_elapsed_ns: u64,
}

/// Runs all three Rust core benchmarks and writes results into `out_stats`.
///
/// # Safety
/// `out_stats` must either be null or point to a valid, properly aligned, writable `RustBenchmarkStats`.
#[no_mangle]
pub unsafe extern "C" fn nexus_rust_run_benchmarks(
    matrix_iters: u64,
    telemetry_samples: u64,
    crypto_blocks: u64,
    out_stats: *mut RustBenchmarkStats,
) -> bool {
    if out_stats.is_null() {
        return false;
    }

    let m_res = simd_compute::run_vector_batch(matrix_iters as usize);
    let (t_risk, t_ns) = simd_compute::process_telemetry_stream(telemetry_samples as usize);
    let (c_acc, c_ns, _) = crypto_ledger::run_crypto_benchmark(crypto_blocks as usize);

    unsafe {
        (*out_stats).matrix_sum = m_res.sum;
        (*out_stats).matrix_elapsed_ns = m_res.elapsed_ns;
        (*out_stats).telemetry_risk = t_risk;
        (*out_stats).telemetry_elapsed_ns = t_ns;
        (*out_stats).crypto_hash = c_acc;
        (*out_stats).crypto_elapsed_ns = c_ns;
    }

    true
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_simd_dot() {
        let res = nexus_rust_simd_dot(1000);
        assert!(res > 0.0);
    }

    #[test]
    fn test_telemetry_risk() {
        let risk = nexus_rust_telemetry_risk(500);
        assert!(risk > 0.0);
    }

    #[test]
    fn test_crypto_blocks() {
        let hash = nexus_rust_crypto_blocks(50);
        assert_ne!(hash, 0);
    }
}
