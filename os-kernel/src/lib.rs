pub mod scheduler;
pub mod vfs;
pub mod kernel;

use std::os::raw::c_char;

static KERNEL_VER: &[u8] = b"NexusOS-Rust-Microkernel-v1.0.0\0";

#[no_mangle]
pub extern "C" fn nexus_kernel_version() -> *const c_char {
    KERNEL_VER.as_ptr() as *const c_char
}
