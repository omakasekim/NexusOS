#ifndef CARBON_HARDWARE_BRIDGE_H
#define CARBON_HARDWARE_BRIDGE_H

#include <cstdint>
#include <cstdio>
#include <chrono>
#include <vector>
#include <string>
#include <cstring>

#ifdef __cplusplus
extern "C" {
#endif

// Simulated hardware port I/O
inline uint8_t Carbon_Inb(uint16_t port) {
    // Read from hardware port (simulated UART/PIT)
    return static_cast<uint8_t>((port ^ 0x5A) & 0xFF);
}

inline void Carbon_Outb(uint16_t port, uint8_t val) {
    // Write to hardware port (simulated)
    (void)port;
    (void)val;
}

// Simulated memory-mapped video buffer (VGA 80x25 characters)
static uint16_t g_VgaBuffer[80 * 25];

inline void Carbon_VgaWriteChar(int x, int y, char c, uint8_t color) {
    if (x >= 0 && x < 80 && y >= 0 && y < 25) {
        g_VgaBuffer[y * 80 + x] = static_cast<uint16_t>((color << 8) | static_cast<uint8_t>(c));
    }
}

inline void Carbon_VgaClear(uint8_t color) {
    uint16_t blank = static_cast<uint16_t>((color << 8) | ' ');
    for (int i = 0; i < 80 * 25; ++i) {
        g_VgaBuffer[i] = blank;
    }
}

// Hardware timer tick
inline uint64_t Carbon_GetHardwareClockNs() {
    auto now = std::chrono::high_resolution_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

#ifdef __cplusplus
}
#endif

#endif // CARBON_HARDWARE_BRIDGE_H
