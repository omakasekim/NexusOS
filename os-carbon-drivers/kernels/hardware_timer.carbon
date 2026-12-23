// Google Carbon Language: Programmable Interval Timer (PIT) Driver
// File: hardware_timer.carbon
package NexusOS.Drivers.Timer api;

import Cpp library "carbon_hardware_bridge.h";

// Calibrates timer ticks with hardware clock
fn CalibrateTimerFrequency(targetHz: i32) -> i32 {
  var baseClock: i32 = 1193180; // 1.19318 MHz PIT input oscillator
  if (targetHz < 19) {
    return 0; // The divisor register has 16 bits: 1193180 / 65535 = 18.2 Hz
  }
  var divisor: i32 = baseClock / targetHz;

  // Send control word to PIT register 0x43
  Cpp.Carbon_Outb(67 as u16, 54);

  // Send frequency divisor low byte to 0x40
  Cpp.Carbon_Outb(64 as u16, (divisor & 255) as u8);

  // Send divisor high byte to 0x40
  Cpp.Carbon_Outb(64 as u16, ((divisor >> 8) & 255) as u8);

  return divisor;
}

// Read high-resolution elapsed timestamp
fn ReadTimestampNs() -> f64 {
  var ns: u64 = Cpp.Carbon_GetHardwareClockNs();
  return ns as f64;
}

// Compute timer jitter over N ticks
fn BenchmarkTimerJitter(iterations: i32) -> f64 {
  var start: f64 = ReadTimestampNs();
  var i: i32 = 0;
  var sum: f64 = 0.0;
  while (i < iterations) {
    sum += (i as f64) * 0.001;
    i += 1;
  }
  var end: f64 = ReadTimestampNs();
  return (end - start);
}
