#ifndef POLYGLOT_BRIDGE_H
#define POLYGLOT_BRIDGE_H

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <chrono>
#include <vector>

#ifdef __cplusplus
extern "C" {
#endif

// High-resolution timer for nanosecond benchmarking
inline uint64_t Cpp_GetNanoseconds() {
    auto now = std::chrono::high_resolution_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

// C++ SIMD-friendly vector norm calculation
inline double Cpp_VectorNorm4D(double x, double y, double z, double w) {
    return std::sqrt(x * x + y * y + z * z + w * w);
}

// C++ Zip inner-product equation for vectorized pairs
inline double Cpp_ZipInnerProduct4D(double a0, double a1, double a2, double a3,
                                    double b0, double b1, double b2, double b3) {
    return (a0 * b0) + (a1 * b1) + (a2 * b2) + (a3 * b3);
}

// C++ high-speed signal filter
inline double Cpp_ApplyLowPassFilter(double current, double previous, double alpha) {
    return alpha * current + (1.0 - alpha) * previous;
}

// C++ fast CRC-like checksum
inline uint32_t Cpp_FastChecksum(const uint8_t* data, size_t length) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < length; ++i) {
        hash ^= data[i];
        hash *= 16777619u;
    }
    return hash;
}

#ifdef __cplusplus
}
#endif

#endif // POLYGLOT_BRIDGE_H
