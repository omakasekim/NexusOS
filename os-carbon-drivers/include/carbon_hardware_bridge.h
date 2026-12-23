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

// Simulated port I/O bus. A port returns the last byte written to it, and 0xFF
// before that, which is what an x86 bus reads where no device answers.
// Nothing here touches real hardware.
struct CarbonPortBus {
    uint8_t latch[65536];
    CarbonPortBus() { std::memset(latch, 0xFF, sizeof(latch)); }
};

static inline CarbonPortBus& Carbon_Ports() {
    static CarbonPortBus bus;
    return bus;
}

inline uint8_t Carbon_Inb(uint16_t port) { return Carbon_Ports().latch[port]; }

inline void Carbon_Outb(uint16_t port, uint8_t val) { Carbon_Ports().latch[port] = val; }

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

// Host clock standing in for a hardware timer
inline uint64_t Carbon_GetHardwareClockNs() {
    auto now = std::chrono::high_resolution_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

#ifdef __cplusplus
}
#endif

#endif // CARBON_HARDWARE_BRIDGE_H
