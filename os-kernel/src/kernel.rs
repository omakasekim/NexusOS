#![allow(dead_code, unused_variables)]
// NexusOS Microkernel Core Engine in Rust
use std::time::Instant;
use crate::scheduler::TaskScheduler;
use crate::vfs::VirtualFileSystem;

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

        kernel.log_dmesg("[    0.000000] NexusOS Microkernel booting on Polyglot Architecture...");
        kernel.log_dmesg("[    0.000120] CPU0: Initializing Page Tables & Identity Mappings (4KB pages)");
        kernel.log_dmesg("[    0.000350] GDT/IDT: Interrupt Descriptor Table configured (256 vectors)");
        kernel.log_dmesg("[    0.000890] MMU: 16 GB Physical RAM detected | Slab Allocator active");
        kernel.log_dmesg("[    0.001420] CarbonBus: Initializing Google Carbon Device Driver Subsystem...");
        kernel.log_dmesg("[    0.002100] CarbonBus: Loaded vga_framebuffer.carbon (Display driver)");
        kernel.log_dmesg("[    0.002800] CarbonBus: Loaded serial_uart.carbon (16550 UART COM1 @ 0x3F8)");
        kernel.log_dmesg("[    0.003400] CarbonBus: Loaded hardware_timer.carbon (PIT Timer @ 1193180 Hz)");
        kernel.log_dmesg("[    0.004100] CarbonBus: Loaded block_device.carbon (64MB NVMe RAMDisk)");
        kernel.log_dmesg("[    0.005500] TaskScheduler: Round-robin preemptive scheduler initialized");
        kernel.log_dmesg("[    0.006200] VFS: Mounting ProcFS on /proc and DevFS on /dev");
        kernel.log_dmesg("[    0.007800] Init: Handing execution to Go Userspace Init (PID 1)");

        kernel
    }

    pub fn log_dmesg(&mut self, msg: &str) {
        if self.dmesg.len() > 100 {
            self.dmesg.remove(0);
        }
        self.dmesg.push(msg.to_string());
    }

    pub fn tick(&mut self) {
        self.ticks += 1;
        self.interrupt_count += 1;
        if self.ticks % 10 == 0 {
            self.scheduler.schedule_next();
        }
    }

    pub fn handle_syscall(&mut self, call_type: &str, arg1: &str, arg2: &str) -> String {
        self.syscall_count += 1;

        match call_type {
            "SYS_UNAME" => {
                "{\"sysname\":\"NexusOS\",\"nodename\":\"nexus-node-01\",\"release\":\"1.0.0-polyglot\",\"version\":\"#1 SMP PREEMPT Rust-Microkernel\",\"machine\":\"arm64/x86_64\"}".into()
            }
            "SYS_PS" => {
                format!("{{\"processes\":{}}}", self.scheduler.list_json())
            }
            "SYS_MEMINFO" => {
                let uptime_sec = self.boot_time.elapsed().as_secs();
                format!(
                    "{{\"total_mb\":16384,\"used_mb\":4096,\"free_mb\":12288,\"kernel_slab_kb\":524288,\"uptime_sec\":{},\"ticks\":{},\"syscalls\":{}}}",
                    uptime_sec, self.ticks, self.syscall_count
                )
            }
            "SYS_DMESG" => {
                let logs: Vec<String> = self.dmesg.iter().map(|s| format!("\"{}\"", s.replace('"', "\\\""))).collect();
                format!("{{\"dmesg\":[{}]}}", logs.join(","))
            }
            "SYS_CAT" => {
                if let Some(content) = self.vfs.read(arg1) {
                    format!("{{\"success\":true,\"path\":\"{}\",\"content\":\"{}\"}}", arg1, content.replace('\n', "\\n").replace('"', "\\\""))
                } else {
                    format!("{{\"success\":false,\"error\":\"No such file or directory: {}\"}}", arg1)
                }
            }
            "SYS_LS" => {
                let entries = self.vfs.list(arg1);
                let json_entries: Vec<String> = entries.iter().map(|e| format!("\"{}\"", e)).collect();
                format!("{{\"success\":true,\"dir\":\"{}\",\"entries\":[{}]}}", arg1, json_entries.join(","))
            }
            "SYS_SPAWN" => {
                let pid = self.scheduler.spawn(arg1, 2, 1, 8192, 3);
                self.log_dmesg(&format!("[+{:.4}s] Process '{}' spawned with PID {}", self.boot_time.elapsed().as_secs_f64(), arg1, pid));
                format!("{{\"success\":true,\"pid\":{},\"name\":\"{}\"}}", pid, arg1)
            }
            "SYS_KILL" => {
                let pid: usize = arg1.parse().unwrap_or(999);
                if self.scheduler.kill(pid) {
                    self.log_dmesg(&format!("[+{:.4}s] Process PID {} terminated by SIGKILL", self.boot_time.elapsed().as_secs_f64(), pid));
                    format!("{{\"success\":true,\"pid\":{}}}", pid)
                } else {
                    format!("{{\"success\":false,\"error\":\"Cannot kill process {}\"}}", pid)
                }
            }
            "SYS_INSMOD" => {
                let driver_name = arg1;
                if !self.active_carbon_drivers.contains(&driver_name.to_string()) {
                    self.active_carbon_drivers.push(driver_name.to_string());
                }
                self.log_dmesg(&format!("[+{:.4}s] Dynamic Carbon Driver '{}' loaded into Kernel Ring 1", self.boot_time.elapsed().as_secs_f64(), driver_name));
                format!("{{\"success\":true,\"driver\":\"{}\",\"status\":\"LOADED_RING_1\"}}", driver_name)
            }
            "SYS_DRIVER_STATUS" => {
                let drivers: Vec<String> = self.active_carbon_drivers.iter().map(|d| format!("\"{}\"", d)).collect();
                format!("{{\"drivers\":[{}],\"subsystem\":\"Google Carbon Hardware Bus\"}}", drivers.join(","))
            }
            _ => {
                format!("{{\"error\":\"Invalid syscall code: {}\"}}", call_type)
            }
        }
    }
}
