// Virtual File System (VFS) in Rust
use std::collections::HashMap;

/// Limits on what clients can store, so that writes cannot exhaust host memory.
pub const MAX_FILES: usize = 1024;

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
        // /proc is generated from live state in KernelCore::read_proc.
        vfs.write("/etc/os-release", "NAME=\"NexusOS\"\nVERSION=\"1.0.0-Polyglot\"\nID=nexusos\nPRETTY_NAME=\"NexusOS Polyglot Microkernel (Rust/Carbon/Go)\"");
        vfs.write("/etc/hostname", "nexus-node-01");
        vfs.write(
            "/dev/carbon_uart0",
            "[UART 16550 Character Device - simulated]",
        );
        vfs.write(
            "/dev/carbon_fb0",
            "[VGA Text Framebuffer 80x25 Character Device - simulated]",
        );
        vfs.write(
            "/dev/carbon_timer0",
            "[PIT Timer Device 1.193MHz - simulated]",
        );
        vfs.write(
            "/dev/carbon_blk0",
            "[NVMe RAMDisk Block Device 64MB - simulated]",
        );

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
        if clean.starts_with("/proc/")
            || clean == "/proc"
            || clean.starts_with("/dev/")
            || clean == "/dev"
        {
            return Err("/proc and /dev are read-only");
        }
        // No file may be a directory of another one.
        let below = format!("{clean}/");
        if self
            .files
            .keys()
            .any(|k| k.starts_with(&below) || clean.starts_with(&format!("{k}/")))
        {
            return Err("path conflicts with an existing file or directory");
        }
        if self.files.len() >= MAX_FILES && !self.files.contains_key(&clean) {
            return Err("file system is full");
        }
        self.files.insert(clean.clone(), content.to_string());
        Ok(clean)
    }

    pub fn remove(&mut self, path: &str) -> bool {
        let Ok(clean) = Self::validate_path(path) else {
            return false;
        };
        if clean.starts_with("/dev/") {
            return false;
        }
        self.files.remove(&clean).is_some()
    }

    pub fn list(&self, dir: &str) -> Vec<String> {
        let mut entries = Vec::new();
        if matches!(dir.trim_end_matches('/'), "/proc") {
            return ["cpuinfo", "drivers", "meminfo", "version"]
                .map(String::from)
                .to_vec();
        }
        if dir == "/" {
            entries.push("proc".to_string());
        }
        let prefix = if dir.ends_with('/') {
            dir.to_string()
        } else {
            format!("{}/", dir)
        };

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
