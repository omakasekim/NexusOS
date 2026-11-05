// High-speed Cryptographic Ledger & Hash Verification in Rust
use std::time::Instant;

#[inline(always)]
fn mix_bytes(h: u32, k: u32) -> u32 {
    let k_mixed = k.wrapping_mul(3432918353);
    let rot1 = k_mixed.rotate_left(15);
    let k_final = rot1.wrapping_mul(461845907);

    let h_mixed = h ^ k_final;
    let rot2 = h_mixed.rotate_left(13);
    (rot2.wrapping_mul(5)).wrapping_add(3864292196)
}

pub fn run_crypto_benchmark(block_count: usize) -> (u32, u64, f64) {
    let start = Instant::now();
    let mut acc: u32 = 2166136261;

    for b in 0..block_count {
        let seed = acc.wrapping_add(b as u32);
        let mut hash = seed;
        for i in 0..16 {
            let chunk = (i as u32).wrapping_mul(1103515245).wrapping_add(12345);
            hash = mix_bytes(hash, chunk);
        }
        acc = mix_bytes(acc, hash);
    }

    let elapsed = start.elapsed();
    let elapsed_ns = elapsed.as_nanos() as u64;
    let ops_per_sec = if elapsed_ns > 0 {
        (block_count as f64) / elapsed.as_secs_f64()
    } else {
        0.0
    };

    (acc, elapsed_ns, ops_per_sec)
}
