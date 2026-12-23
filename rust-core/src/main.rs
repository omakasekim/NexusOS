use std::io::{BufRead, BufReader, Read, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::atomic::{AtomicU64, Ordering};
use std::thread;

mod crypto_ledger;
mod ring_buffer;
mod simd_compute;

/// Longest request line, and largest size of one benchmark run, accepted from a client.
const MAX_REQUEST_BYTES: u64 = 1024;
const MAX_ITERATIONS: usize = 100_000_000;

static TOTAL_REQUESTS: AtomicU64 = AtomicU64::new(0);
static TOTAL_OPS: AtomicU64 = AtomicU64::new(0);

fn handle_client(mut stream: TcpStream) {
    let Ok(read_half) = stream.try_clone() else {
        return;
    };
    let mut reader = BufReader::new(read_half);

    loop {
        let mut raw = Vec::new();
        match reader
            .by_ref()
            .take(MAX_REQUEST_BYTES)
            .read_until(b'\n', &mut raw)
        {
            Ok(0) | Err(_) => break,
            Ok(_) if raw.last() != Some(&b'\n') && raw.len() as u64 == MAX_REQUEST_BYTES => {
                let _ = stream.write_all(b"{\"error\":\"Request is too long\"}\n");
                break;
            }
            Ok(_) => {}
        }
        let line = String::from_utf8_lossy(&raw);

        let trimmed = line.trim();
        TOTAL_REQUESTS.fetch_add(1, Ordering::Relaxed);

        if trimmed == "PING" {
            let _ = stream
                .write_all(b"{\"status\":\"PONG\",\"engine\":\"Rust Core (nexus-daemon)\"}\n");
        } else if trimmed == "STATS" {
            let reqs = TOTAL_REQUESTS.load(Ordering::Relaxed);
            let ops = TOTAL_OPS.load(Ordering::Relaxed);
            let json = format!(
                "{{\"engine\":\"Rust Core\",\"status\":\"ONLINE\",\"total_requests\":{},\"total_ops\":{},\"safety_model\":\"Ownership and borrow checking\"}}\n",
                reqs, ops
            );
            let _ = stream.write_all(json.as_bytes());
        } else if trimmed.starts_with("BENCHMARK") {
            let parts: Vec<&str> = trimmed.split_whitespace().collect();
            let size = |i: usize, default: usize| match parts.get(i) {
                None => Some(default),
                Some(text) => text.parse().ok().filter(|n| *n <= MAX_ITERATIONS),
            };
            let (Some(m_iters), Some(t_samples), Some(c_blocks)) =
                (size(1, 1000), size(2, 500), size(3, 50))
            else {
                let _ = stream.write_all(b"{\"success\":false,\"error\":\"Benchmark sizes must be whole numbers up to 100000000\"}\n");
                continue;
            };

            TOTAL_OPS.fetch_add((m_iters + t_samples + c_blocks) as u64, Ordering::Relaxed);

            let m_res = simd_compute::run_vector_batch(m_iters);
            let (t_risk, t_ns) = simd_compute::process_telemetry_stream(t_samples);
            let (c_acc, c_ns, _) = crypto_ledger::run_crypto_benchmark(c_blocks);

            let json = format!(
                "{{\"success\":true,\"engine\":\"Rust Compute Core\",\"matrix\":{{\"result\":{:.6},\"elapsed_ns\":{},\"ops_sec\":{:.2}}},\"telemetry\":{{\"risk\":{:.6},\"elapsed_ns\":{}}},\"crypto\":{{\"hash\":{},\"elapsed_ns\":{}}}}}\n",
                m_res.sum, m_res.elapsed_ns, m_res.ops_per_sec, t_risk, t_ns, c_acc, c_ns
            );
            let _ = stream.write_all(json.as_bytes());
        } else if trimmed == "QUIT" {
            let _ = stream.write_all(b"{\"status\":\"BYE\"}\n");
            break;
        } else {
            let _ = stream.write_all(b"{\"error\":\"Unknown command\"}\n");
        }
    }
}

fn main() {
    let port = 9091;
    let bind_addr = format!("127.0.0.1:{}", port);
    println!("[Rust Core] Nexus Compute Daemon starting on {}", bind_addr);

    let listener = match TcpListener::bind(&bind_addr) {
        Ok(l) => l,
        Err(e) => {
            eprintln!("[Rust Core] Failed to bind to {}: {}", bind_addr, e);
            std::process::exit(1);
        }
    };

    println!("[Rust Core] Ready for connections.");

    for stream in listener.incoming() {
        match stream {
            Ok(stream) => {
                thread::spawn(move || {
                    handle_client(stream);
                });
            }
            Err(e) => {
                eprintln!("[Rust Core] Connection failed: {}", e);
            }
        }
    }
}
