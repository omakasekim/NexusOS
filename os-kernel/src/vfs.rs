// Virtual File System (VFS) in Rust
use std::collections::HashMap;

pub struct VirtualFileSystem {
    files: HashMap<String, String>,
}

impl Default for VirtualFileSystem {
    fn default() -> Self {
        Self::new()
    }
}

impl VirtualFileSystem {
    pub fn new() -> Self {
        let mut vfs = Self {
            files: HashMap::new(),
        };

        // Initialize standard VFS structure
        vfs.write("/proc/version", "NexusOS Microkernel v1.0.0 (Rust Kernel + Google Carbon Drivers + Go Userspace)");
        vfs.write("/proc/cpuinfo", "Processor: Polyglot Virtual CPU\nArchitecture: ARM64/x86_64 Hybrid\nSIMD Extensions: NEON, AVX2, FMA (Zip-Accelerated)\nHardware Cores: 8");
        vfs.write("/proc/meminfo", "MemTotal: 16777216 kB\nMemFree: 12451840 kB\nKernelSlab: 524288 kB\nPageSize: 4096 bytes");
        vfs.write("/proc/drivers", "Active Carbon Device Drivers:\n- vga_framebuffer (Display, Port 0x3D4, Ring 1)\n- serial_uart (COM1, Port 0x3F8, Ring 1)\n- hardware_timer (PIT, Port 0x40, Ring 1)\n- block_device (RAMDisk, 512B sectors, Ring 1)");
        vfs.write("/etc/os-release", "NAME=\"NexusOS\"\nVERSION=\"1.0.0-Polyglot\"\nID=nexusos\nPRETTY_NAME=\"NexusOS Polyglot Microkernel (Rust/Carbon/Go)\"");
        vfs.write("/etc/hostname", "nexus-node-01");
        vfs.write("/dev/carbon_uart0", "[UART 16550 Character Device - Online]");
        vfs.write("/dev/carbon_fb0", "[VGA Text Framebuffer 80x25 Character Device - Online]");
        vfs.write("/dev/carbon_timer0", "[PIT Timer Device 1.193MHz - Online]");
        vfs.write("/dev/carbon_blk0", "[NVMe RAMDisk Block Device 64MB - Online]");

        vfs
    }

    /// Validates an absolute VFS path, rejecting empty, relative, or traversal (`..`) paths.
    pub fn validate_path(path: &str) -> Result<String, &'static str> {
        if !path.starts_with('/') || path.contains('\0') {
            return Err("path must be absolute and contain no NUL bytes");
        }
        let mut parts = Vec::new();
        for seg in path.split('/') {
            if seg.is_empty() || seg == "." {
                continue;
            }
            if seg == ".." {
                return Err("path traversal ('..') is forbidden");
            }
            parts.push(seg);
        }
        if parts.is_empty() {
            return Err("path cannot target root directory as a file");
        }
        Ok(format!("/{}", parts.join("/")))
    }

    pub fn read(&self, path: &str) -> Option<&String> {
        let clean = Self::validate_path(path).ok()?;
        self.files.get(&clean)
    }

    pub fn write(&mut self, path: &str, content: &str) {
        if let Ok(clean) = Self::validate_path(path) {
            self.files.insert(clean, content.to_string());
        }
    }

    pub fn write_checked(&mut self, path: &str, content: &str) -> Result<String, &'static str> {
        let clean = Self::validate_path(path)?;
        self.files.insert(clean.clone(), content.to_string());
        Ok(clean)
    }

    pub fn remove(&mut self, path: &str) -> bool {
        let Ok(clean) = Self::validate_path(path) else {
            return false;
        };
        self.files.remove(&clean).is_some()
    }

    pub fn list(&self, dir: &str) -> Vec<String> {
        let mut entries = Vec::new();
        let prefix = if dir.ends_with('/') { dir.to_string() } else { format!("{}/", dir) };

        for path in self.files.keys() {
            if let Some(rest) = path.strip_prefix(&prefix) {
                if let Some(sub) = rest.split('/').next() {
                    let entry = sub.to_string();
                    if !entries.contains(&entry) {
                        entries.push(entry);
                    }
                }
            }
        }
        entries.sort();
        entries
    }
}
