// Google Carbon Language: 16550 UART Serial Controller Driver
// File: serial_uart.carbon
package NexusOS.Drivers.Serial api;

import Cpp library "carbon_hardware_bridge.h";

choice BaudRate {
  B9600,
  B19200,
  B38400,
  B115200
}

// Configures UART COM1 hardware registers (0x3F8)
fn InitSerialPort(basePort: i32, divisor: i32) -> i32 {
  // Disable interrupts: Outb(PORT + 1, 0x00)
  Cpp.Carbon_Outb((basePort + 1) as u16, 0);

  // Enable DLAB (set baud rate divisor): Outb(PORT + 3, 0x80)
  Cpp.Carbon_Outb((basePort + 3) as u16, 128);

  // Set divisor low byte
  Cpp.Carbon_Outb(basePort as u16, (divisor & 255) as u8);

  // Set divisor high byte
  Cpp.Carbon_Outb((basePort + 1) as u16, ((divisor >> 8) & 255) as u8);

  // 8 bits, no parity, one stop bit: Outb(PORT + 3, 0x03)
  Cpp.Carbon_Outb((basePort + 3) as u16, 3);

  // Enable FIFO, clear them, with 14-byte threshold: Outb(PORT + 2, 0xC7)
  Cpp.Carbon_Outb((basePort + 2) as u16, 199);

  return 1; // Initialized
}

// Transmit single character byte
fn TransmitByte(basePort: i32, byteVal: i32) -> i32 {
  Cpp.Carbon_Outb(basePort as u16, byteVal as u8);
  return 1;
}

// Driver health check
fn DriverSelfTest(basePort: i32) -> i32 {
  // Loopback mode: the byte that is sent must come back
  Cpp.Carbon_Outb((basePort + 4) as u16, 30);
  Cpp.Carbon_Outb(basePort as u16, 174);
  var received: u8 = Cpp.Carbon_Inb(basePort as u16);
  if ((received as i32) == 174) {
    return 1; // Passed
  }
  return 0;
}
