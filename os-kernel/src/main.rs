use std::io::{BufRead, BufReader, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::Duration;

mod scheduler;
mod vfs;
mod kernel;

use kernel::KernelCore;

fn handle_syscall_client(mut stream: TcpStream, kernel_arc: Arc<Mutex<KernelCore>>) {
    let mut reader = BufReader::new(stream.try_clone().expect("Failed to clone syscall stream"));
    let mut line = String::new();

    while let Ok(bytes_read) = reader.read_line(&mut line) {
        if bytes_read == 0 {
            break;
        }

        let trimmed = line.trim();
        let tokens: Vec<&str> = trimmed.split_whitespace().collect();
        let call_type = tokens.first().copied().unwrap_or("");
        let arg1 = tokens.get(1).copied().unwrap_or("");
        let arg2 = tokens.get(2).copied().unwrap_or("");

        let resp_json = {
            let mut k = kernel_arc.lock().unwrap();
            k.handle_syscall(call_type, arg1, arg2)
        };

        let _ = stream.write_all(resp_json.as_bytes());
        let _ = stream.write_all(b"\n");
        line.clear();
    }
}

fn main() {
    let port = 9092;
    let bind_addr = format!("127.0.0.1:{}", port);
    println!("[NexusOS Kernel] Initializing Rust Microkernel on {}", bind_addr);

    let kernel = Arc::new(Mutex::new(KernelCore::new()));

    // 1. Hardware PIT Timer Tick & Preemptive Scheduler thread (100 Hz = 10ms)
    let kernel_tick = Arc::clone(&kernel);
    thread::spawn(move || {
        loop {
            thread::sleep(Duration::from_millis(10));
            let mut k = kernel_tick.lock().unwrap();
            k.tick();
        }
    });

    // 2. Syscall Listener socket
    let listener = match TcpListener::bind(&bind_addr) {
        Ok(l) => l,
        Err(e) => {
            eprintln!("[NexusOS Kernel] Failed to bind to {}: {}", bind_addr, e);
            std::process::exit(1);
        }
    };

    println!("[NexusOS Kernel] Microkernel online. Ready to dispatch system calls for Go PID 1 & Carbon drivers.");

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
