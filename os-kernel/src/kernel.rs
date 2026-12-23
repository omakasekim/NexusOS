#![allow(dead_code, unused_variables)]
// NexusOS Microkernel Core Engine in Rust
use crate::scheduler::{escape_json_str, TaskScheduler, MAX_PROCESSES, TICKS_PER_QUANTUM};
use crate::vfs::VirtualFileSystem;
use std::time::Instant;

/// Size of the simulated machine. Not a measurement of the host.
const SIM_MEMORY_KB: usize = 16 * 1024 * 1024;
const SIM_SLAB_KB: usize = 512 * 1024;
const MAX_DRIVERS: usize = 64;

pub struct KernelCore {
    pub boot_time: Instant,
    pub ticks: u64,
    pub syscall_count: u64,
    pub interrupt_count: u64,
    pub dmesg: Vec<String>,
    pub scheduler: TaskScheduler,
    pub vfs: VirtualFileSystem,
    pub active_carbon_drivers: Vec<String>,
}

impl Default for KernelCore {
    fn default() -> Self {
        Self::new()
    }
}

impl KernelCore {
    pub fn new() -> Self {
        let mut kernel = Self {
            boot_time: Instant::now(),
            ticks: 0,
            syscall_count: 0,
            interrupt_count: 0,
            dmesg: Vec::new(),
            scheduler: TaskScheduler::new(),
            vfs: VirtualFileSystem::new(),
            active_carbon_drivers: vec![
                "vga_framebuffer.carbon".into(),
                "serial_uart.carbon".into(),
                "hardware_timer.carbon".into(),
                "block_device.carbon".into(),
            ],
        };

        kernel.log_event("NexusOS kernel simulation starting (host process, no hardware access)");
        kernel.log_event(&format!("Simulated memory: {} MB", SIM_MEMORY_KB / 1024));
        for driver in kernel.active_carbon_drivers.clone() {
            kernel.log_event(&format!("Registered Carbon driver {driver}"));
        }
        kernel.log_event("Round-robin scheduler model ready");
        kernel.log_event("VFS ready: /proc, /dev and /etc");

        kernel
    }

    pub fn log_dmesg(&mut self, msg: &str) {
        if self.dmesg.len() >= 100 {
            self.dmesg.remove(0);
        }
        self.dmesg.push(msg.to_string());
    }

    fn log_event(&mut self, msg: &str) {
        self.log_dmesg(&format!(
            "[{:12.6}] {}",
            self.boot_time.elapsed().as_secs_f64(),
            msg
        ));
    }

    /// Simulated memory in use: the process table's sizes plus the slab.
    fn used_memory_kb(&self) -> usize {
        let processes: usize = self.scheduler.processes.iter().map(|p| p.memory_kb).sum();
        (processes + SIM_SLAB_KB).min(SIM_MEMORY_KB)
    }

    /// Contents of the generated files under /proc.
    fn read_proc(&self, path: &str) -> Option<String> {
        Some(match path {
            "/proc/version" => {
                "NexusOS kernel simulation (Rust), Carbon driver kernels, Go gateway".to_string()
            }
            "/proc/cpuinfo" => format!(
                "Processor: simulated, 1 CPU\nHost architecture: {}",
                std::env::consts::ARCH
            ),
            "/proc/meminfo" => format!(
                "MemTotal: {} kB (simulated)\nMemFree: {} kB\nKernelSlab: {} kB",
                SIM_MEMORY_KB,
                SIM_MEMORY_KB - self.used_memory_kb(),
                SIM_SLAB_KB
            ),
            "/proc/drivers" => format!(
                "Registered Carbon drivers:\n- {}",
                self.active_carbon_drivers.join("\n- ")
            ),
            _ => return None,
        })
    }

    /// Splits a request line `CALL [arg1 [rest of line]]` and runs it. The last
    /// argument keeps its spaces, so file contents arrive whole.
    pub fn handle_line(&mut self, line: &str) -> String {
        let line = line.trim_end_matches(['\r', '\n']);
        let mut parts = line.splitn(3, ' ');
        let mut next = || parts.next().unwrap_or("");
        let (call, arg1, arg2) = (next(), next(), next());
        self.handle_syscall(call, arg1, arg2)
    }

    pub fn tick(&mut self) {
        self.ticks += 1;
        self.interrupt_count += 1;
        if self.ticks.is_multiple_of(TICKS_PER_QUANTUM) {
            self.scheduler.schedule_next();
        }
    }

    pub fn handle_syscall(&mut self, call_type: &str, arg1: &str, arg2: &str) -> String {
        self.syscall_count += 1;

        match call_type {
            "SYS_UNAME" => {
                "{\"sysname\":\"NexusOS\",\"nodename\":\"nexus-node-01\",\"release\":\"1.0.0-polyglot\",\"version\":\"kernel simulation\",\"machine\":\"HOSTARCH\"}".replace("HOSTARCH", std::env::consts::ARCH)
            }
            "SYS_PS" => {
                format!("{{\"processes\":{}}}", self.scheduler.list_json())
            }
            "SYS_MEMINFO" => {
                let uptime_sec = self.boot_time.elapsed().as_secs();
                let used_mb = self.used_memory_kb().div_ceil(1024);
                let total_mb = SIM_MEMORY_KB / 1024;
                format!(
                    "{{\"simulated\":true,\"total_mb\":{},\"used_mb\":{},\"free_mb\":{},\"kernel_slab_kb\":{},\"uptime_sec\":{},\"ticks\":{},\"syscalls\":{}}}",
                    total_mb, used_mb, total_mb - used_mb, SIM_SLAB_KB, uptime_sec, self.ticks, self.syscall_count
                )
            }
            "SYS_DMESG" => {
                let logs: Vec<String> = self
                    .dmesg
                    .iter()
                    .map(|s| format!("\"{}\"", escape_json_str(s)))
                    .collect();
                format!("{{\"dmesg\":[{}]}}", logs.join(","))
            }
            "SYS_CAT" => {
                let path = escape_json_str(arg1);
                let clean = VirtualFileSystem::validate_path(arg1).unwrap_or_default();
                if let Some(content) = self.read_proc(&clean).or_else(|| self.vfs.read(arg1).cloned()) {
                    format!(
                        "{{\"success\":true,\"path\":\"{}\",\"content\":\"{}\"}}",
                        path,
                        escape_json_str(&content)
                    )
                } else {
                    format!("{{\"success\":false,\"error\":\"No such file or directory: {}\"}}", path)
                }
            }
            "SYS_WRITE" => match self.vfs.write_checked(arg1, arg2) {
                Ok(clean) => format!(
                    "{{\"success\":true,\"path\":\"{}\",\"bytes\":{}}}",
                    escape_json_str(&clean),
                    arg2.len()
                ),
                Err(err) => format!(
                    "{{\"success\":false,\"error\":\"{}\"}}",
                    escape_json_str(err)
                ),
            },
            "SYS_RM" => {
                if self.vfs.remove(arg1) {
                    format!("{{\"success\":true,\"path\":\"{}\"}}", escape_json_str(arg1))
                } else {
                    format!(
                        "{{\"success\":false,\"error\":\"No such file: {}\"}}",
                        escape_json_str(arg1)
                    )
                }
            }
            "SYS_LS" => {
                let entries = self.vfs.list(arg1);
                let json_entries: Vec<String> = entries
                    .iter()
                    .map(|e| format!("\"{}\"", escape_json_str(e)))
                    .collect();
                format!(
                    "{{\"success\":true,\"dir\":\"{}\",\"entries\":[{}]}}",
                    escape_json_str(arg1),
                    json_entries.join(",")
                )
            }
            "SYS_SPAWN" => {
                if arg1.is_empty() {
                    return "{\"success\":false,\"error\":\"A process needs a name\"}".into();
                }
                if self.scheduler.processes.len() >= MAX_PROCESSES {
                    return "{\"success\":false,\"error\":\"Process table is full, kill and reap processes first\"}".into();
                }
                let pid = self.scheduler.spawn(arg1, 2, 1, 8192, 3);
                self.log_event(&format!("Process '{}' spawned with PID {}", arg1, pid));
                format!("{{\"success\":true,\"pid\":{},\"name\":\"{}\"}}", pid, escape_json_str(arg1))
            }
            "SYS_KILL" => {
                let Ok(pid) = arg1.parse::<usize>() else {
                    return format!("{{\"success\":false,\"error\":\"Not a process id: {}\"}}", escape_json_str(arg1));
                };
                if self.scheduler.kill(pid) {
                    self.log_event(&format!("Process PID {} terminated by SIGKILL", pid));
                    format!("{{\"success\":true,\"pid\":{}}}", pid)
                } else {
                    format!("{{\"success\":false,\"error\":\"Cannot kill process {}\"}}", pid)
                }
            }
            "SYS_REAP" => {
                let reaped = self.scheduler.reap_zombies();
                format!("{{\"success\":true,\"reaped\":{}}}", reaped)
            }
            "SYS_INSMOD" => {
                let driver_name = arg1;
                if !driver_name.ends_with(".carbon") || driver_name.contains('/') {
                    return "{\"success\":false,\"error\":\"Expected a driver name such as my_driver.carbon\"}".into();
                }
                if self.active_carbon_drivers.len() >= MAX_DRIVERS {
                    return "{\"success\":false,\"error\":\"Driver registry is full\"}".into();
                }
                if !self.active_carbon_drivers.contains(&driver_name.to_string()) {
                    self.active_carbon_drivers.push(driver_name.to_string());
                }
                self.log_event(&format!("Registered Carbon driver '{}'", driver_name));
                format!("{{\"success\":true,\"driver\":\"{}\",\"status\":\"REGISTERED\"}}", escape_json_str(driver_name))
            }
            "SYS_DRIVER_STATUS" => {
                let drivers: Vec<String> = self
                    .active_carbon_drivers
                    .iter()
                    .map(|d| format!("\"{}\"", escape_json_str(d)))
                    .collect();
                format!("{{\"drivers\":[{}],\"subsystem\":\"Carbon driver registry (simulated hardware)\"}}", drivers.join(","))
            }
            _ => {
                format!("{{\"error\":\"Invalid syscall code: {}\"}}", escape_json_str(call_type))
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::scheduler::ProcessState;

    #[test]
    fn scheduler_maintains_single_running_process_invariant() {
        let mut kernel = KernelCore::new();
        for _ in 0..80 {
            kernel.tick();
            let running = kernel
                .scheduler
                .processes
                .iter()
                .filter(|p| p.state == ProcessState::Running)
                .count();
            assert_eq!(
                running, 1,
                "exactly one process may be RUNNING on single CPU"
            );
        }
        assert!(kernel.scheduler.context_switches >= 8);
    }

    #[test]
    fn protected_pids_cannot_be_killed_and_zombies_can_be_reaped() {
        let mut kernel = KernelCore::new();
        for pid in 0..=4 {
            assert!(!kernel.scheduler.kill(pid));
        }
        let pid = kernel.scheduler.spawn("worker", 2, 1, 4096, 3);
        assert!(pid >= 5);
        assert!(kernel.scheduler.kill(pid));
        let reap_resp = kernel.handle_syscall("SYS_REAP", "", "");
        assert_eq!(reap_resp, "{\"success\":true,\"reaped\":1}");
        assert!(kernel.scheduler.processes.iter().all(|p| p.pid != pid));
    }

    #[test]
    fn vfs_rejects_traversal_and_supports_write_read_list() {
        let mut kernel = KernelCore::new();
        let bad = kernel.handle_syscall("SYS_WRITE", "/etc/../shadow", "nope");
        assert!(bad.contains("\"success\":false"), "{bad}");
        assert!(kernel.vfs.read("/etc/../hostname").is_none());

        let ok = kernel.handle_syscall("SYS_WRITE", "/tmp/hello.txt", "line1\n\"quoted\"");
        assert!(ok.contains("\"success\":true"), "{ok}");
        let cat = kernel.handle_syscall("SYS_CAT", "/tmp/hello.txt", "");
        assert!(cat.contains("line1\\n\\\"quoted\\\""), "{cat}");
        assert_eq!(kernel.vfs.list("/tmp"), vec!["hello.txt".to_string()]);
    }

    #[test]
    fn dmesg_ring_buffer_is_bounded_and_json_safe() {
        let mut kernel = KernelCore::new();
        for i in 0..150 {
            kernel.log_dmesg(&format!("entry \"{i}\" \\ test"));
        }
        assert_eq!(kernel.dmesg.len(), 100);
        let resp = kernel.handle_syscall("SYS_DMESG", "", "");
        assert!(resp.starts_with("{\"dmesg\":[") && resp.ends_with("]}"));
        assert!(resp.contains("\\\"149\\\" \\\\ test"));
    }

    #[test]
    fn written_content_keeps_its_spaces() {
        let mut kernel = KernelCore::new();
        let resp = kernel.handle_line("SYS_WRITE /tmp/a two  words here\r\n");
        assert_eq!(resp, "{\"success\":true,\"path\":\"/tmp/a\",\"bytes\":15}");
        assert_eq!(kernel.vfs.read("/tmp/a").unwrap(), "two  words here");
        assert!(kernel
            .handle_line("SYS_WRITE /tmp/a/b x")
            .contains("conflicts"));
        assert!(kernel
            .handle_line("SYS_WRITE /proc/version x")
            .contains("read-only"));
    }

    #[test]
    fn kill_needs_a_live_process_id() {
        let mut kernel = KernelCore::new();
        kernel.scheduler.next_pid = 999;
        assert_eq!(kernel.scheduler.spawn("worker", 2, 1, 4096, 3), 999);
        assert!(kernel
            .handle_line("SYS_KILL abc")
            .contains("Not a process id"));
        assert!(kernel
            .scheduler
            .processes
            .iter()
            .all(|p| p.state != ProcessState::Zombie));
        assert!(kernel
            .handle_line("SYS_KILL 999")
            .contains("\"success\":true"));
        assert!(kernel
            .handle_line("SYS_KILL 999")
            .contains("\"success\":false"));
    }

    #[test]
    fn cpu_time_adds_up_to_elapsed_ticks() {
        let mut kernel = KernelCore::new();
        for _ in 0..500 {
            kernel.tick();
        }
        let total: u64 = kernel
            .scheduler
            .processes
            .iter()
            .map(|p| p.cpu_time_ns)
            .sum();
        assert_eq!(total, 500 * crate::scheduler::TICK_NS);
    }

    #[test]
    fn process_table_and_memory_are_bounded_and_consistent() {
        let mut kernel = KernelCore::new();
        let before = kernel.used_memory_kb();
        for _ in 0..400 {
            kernel.handle_line("SYS_SPAWN worker");
        }
        assert_eq!(kernel.scheduler.processes.len(), MAX_PROCESSES);
        assert_eq!(kernel.used_memory_kb(), before + (MAX_PROCESSES - 5) * 8192);
        let meminfo = kernel.handle_line("SYS_CAT /proc/meminfo");
        assert!(
            meminfo.contains(&format!(
                "MemFree: {} kB",
                SIM_MEMORY_KB - kernel.used_memory_kb()
            )),
            "{meminfo}"
        );
        assert!(kernel.handle_line("SYS_LS /").contains("\"proc\""));
    }
}
