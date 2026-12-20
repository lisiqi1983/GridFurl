#pragma once
// Freestanding subset shared by the native implementation and the WebAssembly reader.
#include <stdint.h>
#include <stddef.h>

#ifndef GF_NS
#define GF_NS gf
#endif
namespace GF_NS {
using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i16 = int16_t;
static_assert(sizeof(float) == 4 && sizeof(int) == 4, "Requires binary32 and 32-bit int");
constexpr unsigned MAX_N = 65536;
constexpr unsigned MAX_D = 256;
constexpr unsigned MAX_BANDS = 25;

inline unsigned min_u(unsigned a, unsigned b) {
    return a < b ? a : b;
}
inline unsigned max_u(unsigned a, unsigned b) {
    return a > b ? a : b;
}
inline unsigned ceildiv(unsigned a, unsigned b) {
    return a / b + (a % b != 0);
}
inline void fill0(void *p, size_t n) {
    __builtin_memset(p, 0, n);
}
inline void copy(void *p, const void *src, size_t n) {
    __builtin_memcpy(p, src, n);
}
inline u16 read16(const u8 *p) {
    return u16(p[0] | (u32(p[1]) << 8));
}
inline u32 read32(const u8 *p) {
    return read16(p) | u32(read16(p + 2)) << 16;
}
inline u64 read64(const u8 *p) {
    return read32(p) | u64(read32(p + 4)) << 32;
}
inline void put16(u8 *d, u16 n) {
    d[0] = u8(n);
    d[1] = u8(n >> 8);
}
inline void put32(u8 *d, u32 n) {
    put16(d, u16(n));
    put16(d + 2, u16(n >> 16));
}
inline void put64(u8 *d, u64 n) {
    put32(d, u32(n));
    put32(d + 4, u32(n >> 32));
}
inline float as_float(u32 x) {
    float f;
    copy(&f, &x, 4);
    return f;
}
inline u32 as_word(float f) {
    u32 x;
    copy(&x, &f, 4);
    return x;
}
inline float readf(const u8 *p) {
    return as_float(read32(p));
}
inline bool finite(float f) {
    return (as_word(f) & 0x7f800000u) != 0x7f800000u;
}
inline unsigned mag(int v) {
    return unsigned(v < 0 ? -v : v);
}
inline unsigned log2i(unsigned v) {
    return 31u - unsigned(__builtin_clz(v));
} // v != 0
inline unsigned bitlen(unsigned v) {
    return v ? log2i(v) + 1 : 0;
}

struct Shape {
    unsigned y, x, t;
    unsigned count() const { return y * x * t; }
    bool valid() const {
        return y && y <= MAX_D && x && x <= MAX_D && t && t <= MAX_D && count() <= MAX_N;
    }
};
struct Strides {
    size_t y, x;
    static Strides packed(Shape d) { return {size_t(d.x) * d.t, d.t}; }
};
} // namespace GF_NS
