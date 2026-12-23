use std::io::{BufRead, BufReader, Read, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::{Arc, Mutex, PoisonError};
use std::thread;
use std::time::Duration;

mod kernel;
mod scheduler;
mod vfs;

use kernel::KernelCore;

/// Longest request line accepted from a client.
const MAX_REQUEST_BYTES: u64 = 64 * 1024;

fn handle_syscall_client(mut stream: TcpStream, kernel_arc: Arc<Mutex<KernelCore>>) {
    let Ok(read_half) = stream.try_clone() else {
        return;
    };
    let mut reader = BufReader::new(read_half);

    loop {
        let mut line = Vec::new();
        // One byte more than allowed tells an over-long request from one that just fits.
        match reader
            .by_ref()
            .take(MAX_REQUEST_BYTES + 1)
            .read_until(b'\n', &mut line)
        {
            Ok(0) | Err(_) => return,
            Ok(n) if n as u64 > MAX_REQUEST_BYTES => {
                let _ =
                    stream.write_all(b"{\"success\":false,\"error\":\"Request is too long\"}\n");
                return;
            }
            Ok(_) => {}
        }

        let resp_json = {
            let mut k = kernel_arc.lock().unwrap_or_else(PoisonError::into_inner);
            k.handle_line(&String::from_utf8_lossy(&line))
        };

        if stream
            .write_all(resp_json.as_bytes())
            .and_then(|()| stream.write_all(b"\n"))
            .is_err()
        {
            return;
        }
    }
}

fn main() {
    let port = 9092;
    let bind_addr = format!("127.0.0.1:{}", port);
    println!(
        "[NexusOS Kernel] Initializing Rust Microkernel on {}",
        bind_addr
    );

    let kernel = Arc::new(Mutex::new(KernelCore::new()));

    // 1. Simulated timer tick (100 Hz) driving the scheduler model
    let kernel_tick = Arc::clone(&kernel);
    thread::spawn(move || loop {
        thread::sleep(Duration::from_millis(10));
        let mut k = kernel_tick.lock().unwrap_or_else(PoisonError::into_inner);
        k.tick();
    });

    // 2. Syscall Listener socket
    let listener = match TcpListener::bind(&bind_addr) {
        Ok(l) => l,
        Err(e) => {
            eprintln!("[NexusOS Kernel] Failed to bind to {}: {}", bind_addr, e);
            std::process::exit(1);
        }
    };

    println!("[NexusOS Kernel] Kernel simulation online, answering system calls.");

    for stream in listener.incoming() {
        match stream {
            Ok(stream) => {
                let k_clone = Arc::clone(&kernel);
                thread::spawn(move || {
                    handle_syscall_client(stream, k_clone);
                });
            }
            Err(e) => {
                eprintln!("[NexusOS Kernel] Connection error: {}", e);
            }
        }
    }
}
