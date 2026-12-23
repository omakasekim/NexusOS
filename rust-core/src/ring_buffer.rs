#![allow(dead_code)]
// Fixed-size ring buffer for telemetry packets. push and pop take &mut self, so it
// has one owner at a time; share it between threads behind a Mutex.
use std::sync::atomic::{AtomicUsize, Ordering};

const BUFFER_CAPACITY: usize = 1024 * 16; // 16K slots

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct TelemetryPacket {
    pub timestamp_ns: u64,
    pub sensor_id: u32,
    pub temperature: f32,
    pub pressure: f32,
    pub vibration: f32,
    pub anomaly_score: f32,
}

pub struct TelemetryRingBuffer {
    buffer: Vec<TelemetryPacket>,
    head: AtomicUsize,
    tail: AtomicUsize,
    total_pushed: AtomicUsize,
    total_popped: AtomicUsize,
}

impl TelemetryRingBuffer {
    pub fn new() -> Self {
        let mut buf = Vec::with_capacity(BUFFER_CAPACITY);
        for _ in 0..BUFFER_CAPACITY {
            buf.push(TelemetryPacket::default());
        }
        Self {
            buffer: buf,
            head: AtomicUsize::new(0),
            tail: AtomicUsize::new(0),
            total_pushed: AtomicUsize::new(0),
            total_popped: AtomicUsize::new(0),
        }
    }

    pub fn push(&mut self, packet: TelemetryPacket) -> bool {
        let current_tail = self.tail.load(Ordering::Relaxed);
        let current_head = self.head.load(Ordering::Acquire);

        let next_tail = (current_tail + 1) % BUFFER_CAPACITY;
        if next_tail == current_head {
            // Buffer full, drop packet
            return false;
        }

        self.buffer[current_tail] = packet;
        self.tail.store(next_tail, Ordering::Release);
        self.total_pushed.fetch_add(1, Ordering::Relaxed);
        true
    }

    pub fn pop(&mut self) -> Option<TelemetryPacket> {
        let current_head = self.head.load(Ordering::Relaxed);
        let current_tail = self.tail.load(Ordering::Acquire);

        if current_head == current_tail {
            return None; // Buffer empty
        }

        let packet = self.buffer[current_head];
        let next_head = (current_head + 1) % BUFFER_CAPACITY;
        self.head.store(next_head, Ordering::Release);
        self.total_popped.fetch_add(1, Ordering::Relaxed);
        Some(packet)
    }

    pub fn stats(&self) -> (usize, usize, usize) {
        let pushed = self.total_pushed.load(Ordering::Relaxed);
        let popped = self.total_popped.load(Ordering::Relaxed);
        let current_len = pushed.saturating_sub(popped);
        (pushed, popped, current_len)
    }
}

impl Default for TelemetryRingBuffer {
    fn default() -> Self {
        Self::new()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn keeps_order_across_the_wrap_and_drops_when_full() {
        let mut rb = TelemetryRingBuffer::new();
        let packet = |id| TelemetryPacket {
            sensor_id: id,
            ..Default::default()
        };
        for round in 0..3u32 {
            for i in 0..(BUFFER_CAPACITY as u32 - 1) {
                assert!(rb.push(packet(round * 100_000 + i)));
            }
            assert!(!rb.push(packet(7)));
            for i in 0..(BUFFER_CAPACITY as u32 - 1) {
                assert_eq!(rb.pop().unwrap().sensor_id, round * 100_000 + i);
            }
            assert!(rb.pop().is_none());
        }
        assert_eq!(rb.stats().2, 0);
    }
}
