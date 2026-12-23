// Google Carbon Language: VGA & Framebuffer Terminal Device Driver
// File: vga_framebuffer.carbon
package NexusOS.Drivers.Display api;

import Cpp library "carbon_hardware_bridge.h";

// Choice representing display color schemes
choice TerminalColor {
  Black,
  Blue,
  Green,
  Cyan,
  Red,
  Magenta,
  Brown,
  White
}

// Clears the text terminal with attribute byte
fn InitDisplay(backgroundColor: i32) -> i32 {
  Cpp.Carbon_VgaClear(backgroundColor as u8);
  return 0;
}

// Renders string header to memory-mapped buffer
fn DrawStatusLine(columns: i32, statusByte: i32) -> i32 {
  var col: i32 = 0;
  while (col < columns) {
    Cpp.Carbon_VgaWriteChar(col, 0, '=' as i8, statusByte as u8);
    col += 1;
  }
  return columns;
}

// Driver health probe
fn ProbeDevice(portBase: i32) -> i32 {
  var status: u8 = Cpp.Carbon_Inb(portBase as u16);
  if ((status as i32) != 255) { // 255: nothing answers on this port
    return 1; // Online
  }
  return 0;
}
