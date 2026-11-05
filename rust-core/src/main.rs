use std::io::{BufRead, BufReader, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::atomic::{AtomicU64, Ordering};
use std::thread;

mod simd_compute;
mod ring_buffer;
mod crypto_ledger;

static TOTAL_REQUESTS: AtomicU64 = AtomicU64::new(0);
static TOTAL_OPS: AtomicU64 = AtomicU64::new(0);

fn handle_client(mut stream: TcpStream) {
    let _peer = stream.peer_addr().map(|p| p.to_string()).unwrap_or_else(|_| "unknown".into());
    let mut reader = BufReader::new(stream.try_clone().expect("Failed to clone stream"));
    let mut line = String::new();

    while let Ok(bytes_read) = reader.read_line(&mut line) {
        if bytes_read == 0 {
            break; // Connection closed
        }

        let trimmed = line.trim();
        TOTAL_REQUESTS.fetch_add(1, Ordering::Relaxed);

        if trimmed == "PING" {
            let _ = stream.write_all(b"{\"status\":\"PONG\",\"engine\":\"Rust Core (nexus-daemon)\"}\n");
        } else if trimmed == "STATS" {
            let reqs = TOTAL_REQUESTS.load(Ordering::Relaxed);
            let ops = TOTAL_OPS.load(Ordering::Relaxed);
            let json = format!(
                "{{\"engine\":\"Rust Core\",\"status\":\"ONLINE\",\"total_requests\":{},\"total_ops\":{},\"safety_model\":\"Ownership & Borrow Checker (0 Data Races)\"}}\n",
                reqs, ops
            );
            let _ = stream.write_all(json.as_bytes());
        } else if trimmed.starts_with("BENCHMARK") {
            let parts: Vec<&str> = trimmed.split_whitespace().collect();
            let m_iters: usize = parts.get(1).and_then(|s| s.parse().ok()).unwrap_or(1000);
            let t_samples: usize = parts.get(2).and_then(|s| s.parse().ok()).unwrap_or(500);
            let c_blocks: usize = parts.get(3).and_then(|s| s.parse().ok()).unwrap_or(50);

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

        line.clear();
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

    println!("[Rust Core] Ready for high-throughput IPC/TCP connections.");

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
