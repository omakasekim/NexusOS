#![allow(dead_code, unused_variables)]
// NexusOS Task Scheduler & Process Control Block (PCB) in Rust
use std::time::Instant;

/// Upper bound on process table entries, zombies included.
pub const MAX_PROCESSES: usize = 256;
/// Timer ticks per scheduling quantum, and the length of one tick (100 Hz).
pub const TICKS_PER_QUANTUM: u64 = 10;
pub const TICK_NS: u64 = 10_000_000;

#[derive(Debug, Clone, PartialEq)]
pub enum ProcessState {
    Running,
    Ready,
    Blocked,
    Zombie,
}

impl ProcessState {
    pub fn as_str(&self) -> &'static str {
        match self {
            ProcessState::Running => "RUNNING",
            ProcessState::Ready => "READY",
            ProcessState::Blocked => "BLOCKED",
            ProcessState::Zombie => "ZOMBIE",
        }
    }
}

#[derive(Debug, Clone)]
pub struct ProcessControlBlock {
    pub pid: usize,
    pub ppid: usize,
    pub name: String,
    pub state: ProcessState,
    pub priority: u8,
    pub memory_kb: usize,
    pub cpu_time_ns: u64,
    pub created_at: Instant,
    pub ring_level: u8, // Ring 0 (Kernel), Ring 1 (Drivers/Carbon), Ring 3 (Userspace/Go)
}

pub struct TaskScheduler {
    pub processes: Vec<ProcessControlBlock>,
    pub current_pid: usize,
    pub next_pid: usize,
    pub context_switches: u64,
}

impl Default for TaskScheduler {
    fn default() -> Self {
        Self::new()
    }
}

impl TaskScheduler {
    pub fn new() -> Self {
        let mut scheduler = Self {
            processes: Vec::new(),
            current_pid: 0,
            next_pid: 0,
            context_switches: 0,
        };

        // Bootstrap Core Kernel Processes
        scheduler.spawn("[kernel_idle]", 0, 0, 1024, 0); // PID 0: Rust Microkernel Core (Ring 0)
        scheduler.spawn("nexus_init", 1, 0, 16384, 3); // PID 1: Go Userspace Init (Ring 3)
        scheduler.spawn("carbon_driver_bus", 2, 0, 4096, 1); // PID 2: Google Carbon Driver Bus (Ring 1)
        scheduler.spawn("vfs_daemon", 3, 0, 2048, 0); // PID 3: Virtual File System Daemon
        scheduler.spawn("kswapd0", 4, 0, 1024, 0); // PID 4: Memory Page Reclaim

        scheduler
    }

    pub fn spawn(
        &mut self,
        name: &str,
        priority: u8,
        ppid: usize,
        mem_kb: usize,
        ring: u8,
    ) -> usize {
        let pid = self.next_pid;
        self.next_pid += 1;

        let pcb = ProcessControlBlock {
            pid,
            ppid,
            name: name.to_string(),
            state: if pid == 0 {
                ProcessState::Running
            } else {
                ProcessState::Ready
            },
            priority,
            memory_kb: mem_kb,
            cpu_time_ns: 0,
            created_at: Instant::now(),
            ring_level: ring,
        };

        self.processes.push(pcb);
        pid
    }

    pub fn kill(&mut self, pid: usize) -> bool {
        if pid <= 4 {
            // Cannot kill essential system processes (kernel, init, drivers)
            return false;
        }

        if let Some(pos) = self
            .processes
            .iter()
            .position(|p| p.pid == pid && p.state != ProcessState::Zombie)
        {
            self.processes[pos].state = ProcessState::Zombie;
            return true;
        }
        false
    }

    /// Reaps all terminated zombie processes and returns the number removed.
    pub fn reap_zombies(&mut self) -> usize {
        let before = self.processes.len();
        self.processes.retain(|p| p.state != ProcessState::Zombie);
        before - self.processes.len()
    }

    pub fn schedule_next(&mut self) -> usize {
        if self.processes.is_empty() {
            return 0;
        }

        self.context_switches += 1;
        let prev_pid = self.current_pid;

        // Demote the currently running task back to Ready and account one quantum.
        if let Some(prev) = self.processes.iter_mut().find(|p| p.pid == prev_pid) {
            if prev.state == ProcessState::Running {
                prev.state = ProcessState::Ready;
                prev.cpu_time_ns += TICKS_PER_QUANTUM * TICK_NS;
            }
        }

        // Find next Ready process with pid > prev_pid, wrapping around from index 0.
        let next_idx = self
            .processes
            .iter()
            .position(|p| p.pid > prev_pid && p.state == ProcessState::Ready)
            .or_else(|| {
                self.processes
                    .iter()
                    .position(|p| p.state == ProcessState::Ready)
            })
            .unwrap_or(0);

        self.current_pid = self.processes[next_idx].pid;
        self.processes[next_idx].state = ProcessState::Running;
        self.current_pid
    }

    pub fn list_json(&self) -> String {
        let mut items = Vec::new();
        for p in &self.processes {
            let ring_str = match p.ring_level {
                0 => "Ring 0 [Kernel]",
                1 => "Ring 1 [Carbon Driver]",
                _ => "Ring 3 [Userspace/Go]",
            };
            let escaped_name = escape_json_str(&p.name);
            items.push(format!(
                "{{\"pid\":{},\"ppid\":{},\"name\":\"{}\",\"state\":\"{}\",\"ring\":\"{}\",\"memory_kb\":{},\"cpu_ns\":{}}}",
                p.pid, p.ppid, escaped_name, p.state.as_str(), ring_str, p.memory_kb, p.cpu_time_ns
            ));
        }
        format!("[{}]", items.join(","))
    }
}

pub(crate) fn escape_json_str(input: &str) -> String {
    let mut out = String::with_capacity(input.len());
    for ch in input.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if (c as u32) < 0x20 => out.push_str(&format!("\\u{:04x}", c as u32)),
            c => out.push(c),
        }
    }
    out
}
