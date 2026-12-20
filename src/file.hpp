#pragma once
#include "grid.hpp"
#include "ans.hpp"
#if !defined(__wasm__) && (defined(__x86_64__) || defined(__i386__))
#include <immintrin.h>
#endif

namespace GF_NS {
constexpr unsigned HEADER = 64, PAGE = 256;
constexpr unsigned MAX_TILES = 1u << 27;
constexpr unsigned RAW = 0, CONSTANT = 1, PREDICTED = 2, WORDS = 3, PATCHES = 4, SCALED = 10;

// Independent checksums make a range read sufficient for one tile.
struct CrcTable {
    u32 t[1024];
    void init() {
        for (unsigned i = 0; i < 256; ++i) {
            u32 x = i;
            for (int j = 0; j < 8; ++j)
                x = (x >> 1) ^ (0x82f63b78u & (0u - (x & 1u)));
            t[i] = x;
        }
        for (unsigned i = 256; i < 1024; ++i) {
            u32 x = t[i - 256];
            t[i] = t[x & 255] ^ (x >> 8);
        }
    }
};
inline u32 crc_portable(const u8 *p, size_t n) {
#if defined(__wasm__)
    // One instance is owned by one thread and the zeroed BSS is free
    // in the download. Build the table lazily on the first header.
    static CrcTable table;
    if (!table.t[1])
        table.init();
#else
    static const CrcTable table = []() {
        CrcTable v;
        v.init();
        return v;
    }();
#endif
    auto t = table.t;
    u32 x = ~0u;
    while (n >= 4) {
        u32 word;
        copy(&word, p, 4);
        x ^= word;
        x = t[768 + (x & 255)] ^ t[512 + (x >> 8 & 255)] ^ t[256 + (x >> 16 & 255)] ^ t[x >> 24];
        n -= 4;
        p += 4;
    }
    while (n--)
        x = t[(x ^ *p++) & 255] ^ (x >> 8);
    return ~x;
}
#if !defined(__wasm__) && defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
__attribute__((target("sse4.2"))) inline u32 crc_hw(const u8 *p, size_t n) {
    u32 c = ~0u;
    while (n >= 8) {
        c = u32(_mm_crc32_u64(c, read64(p)));
        n -= 8;
        p += 8;
    }
    while (n--)
        c = _mm_crc32_u8(c, *p++);
    return ~c;
}
inline u32 crc(const u8 *p, size_t n) {
    return __builtin_cpu_supports("sse4.2") ? crc_hw(p, n) : crc_portable(p, n);
}
#else
inline u32 crc(const u8 *p, size_t n) {
    return crc_portable(p, n);
}
#endif

struct Layout {
    Shape d, tile;
    unsigned rank, ny, nx, nt, count;
    float eps;
    bool setup() {
        if (rank < 1 || rank > 3 || !d.y || !d.x || !d.t || (rank < 3 && d.y != 1) ||
            (rank < 2 && d.x != 1) || !tile.valid() || (rank < 3 && tile.y != 1) ||
            (rank < 2 && tile.x != 1) || !finite(eps) || eps < 0)
            return false;
        ny = ceildiv(d.y, tile.y);
        nx = ceildiv(d.x, tile.x);
        nt = ceildiv(d.t, tile.t);
        if (u64(ny) * nx > MAX_TILES / nt)
            return false;
        count = ny * nx * nt;
        return true;
    }
    u64 elements() const { return u64(d.y) * d.x * d.t; }
    unsigned pages() const { return ceildiv(count, PAGE); }
    unsigned directory_end() const { return HEADER + 8 * pages() + 8 * count; }
    Shape origin(unsigned i) const {
        return {i / nt / nx * tile.y, i / nt % nx * tile.x, i % nt * tile.t};
    }
    Shape shape(unsigned i) const {
        auto v = origin(i);
        return {min_u(tile.y, d.y - v.y), min_u(tile.x, d.x - v.x), min_u(tile.t, d.t - v.t)};
    }
    size_t start(unsigned i) const {
        auto v = origin(i);
        return (size_t(v.y) * d.x + v.x) * d.t + v.t;
    }
};

struct Header : Layout {
    unsigned size, models;
    u64 bytes;
    bool parse(const u8 *b, size_t length) {
        if (length < HEADER || read64(b) != 0x6c72754664697247ull || b[8] != 1 || b[11] || b[27] ||
            read64(b + 48) || read32(b + 60) != crc(b, 60))
            return false;
        rank = b[9];
        models = b[10];
        d = {read32(b + 12), read32(b + 16), read32(b + 20)};
        tile = {b[24] + 1u, b[25] + 1u, b[26] + 1u};
        eps = readf(b + 28);
        if (!setup() || read32(b + 32) != count || models > MODELS)
            return false;
        size = read32(b + 36);
        bytes = read64(b + 40);
        return size >= directory_end() && size <= directory_end() + models * BINS * 4 && bytes >= size &&
               bytes <= size + elements() * 4 + count;
    }
};
struct Scratch {
    alignas(64) i16 grid[MAX_N];
    alignas(64) i16 q[MAX_N];
};
struct Index : Header {
    const u8 *data;
    const Model *tables;
    const u8 *entry(unsigned i) const { return data + HEADER + 8 * pages() + 8 * i; }
    unsigned base(unsigned i) const { return i % PAGE ? read32(entry(i - 1)) : 0; }
    unsigned length(unsigned i) const { return read32(entry(i)) - base(i); }
    u64 offset(unsigned i) const { return read64(data + HEADER + 8 * (i / PAGE)) + base(i); }
    bool open(const u8 *b, size_t n, Model *pool, unsigned capacity) {
        if (!parse(b, n) || size > n || models > capacity ||
            crc(b + HEADER, size - HEADER) != read32(b + 56))
            return false;
        data = b;
        tables = pool;
        u64 pos = size;
        for (unsigned i = 0; i < count; ++i) {
            unsigned m = length(i);
            if (offset(i) != pos || m > 1 + 4 * shape(i).count())
                return false;
            pos += m;
        }
        if (pos != bytes)
            return false;
        Reader r{b + directory_end(), size - directory_end()};
        for (unsigned m = 0; m < models; ++m)
            if (!pool[m].load(r))
                return false;
        return !r.n;
    }

    bool decode(unsigned i, const u8 *p, size_t len, float *out, Strides str, Scratch &s) const;
};

inline void integrate(i16 *q, unsigned n, unsigned stride) {
    if (stride == 1) {
        unsigned j = 0;
        int v = 0;
#if defined(__SSE2__) && defined(__x86_64__)
        if (n >= 32) {
            __m128i sum = _mm_setzero_si128();
            for (; j + 8 <= n; j += 8) {
                __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i *>(q + j));
                a = _mm_add_epi16(a, _mm_slli_si128(a, 2));
                a = _mm_add_epi16(a, _mm_slli_si128(a, 4));
                a = _mm_add_epi16(a, _mm_slli_si128(a, 8));
                a = _mm_add_epi16(a, sum);
                _mm_storeu_si128(reinterpret_cast<__m128i *>(q + j), a);
                sum = _mm_shuffle_epi32(_mm_shufflehi_epi16(a, 255), 255);
            }
            v = _mm_cvtsi128_si32(sum) & 65535;
        }
#endif
        for (; j < n; ++j) {
            v = i16(v + q[j]);
            q[j] = i16(v);
        }
    } else
        for (unsigned j = stride; j < n; ++j)
            q[j] = i16(q[j] + q[j - stride]);
}

inline bool Index::decode(unsigned i, const u8 *p, size_t len, float *out, Strides str,
                          Scratch &s) const {
    if (i >= count || length(i) != len || read32(entry(i) + 4) != crc(p, len))
        return false;
    Shape k = shape(i);
    unsigned n = k.count();
    unsigned tag = len ? *p : CONSTANT;
    if (tag <= CONSTANT) {
        if (len && len != (tag == RAW ? 1 + 4 * n : 5))
            return false;
        u32 value = len ? read32(p + 1) : 0;
        for (unsigned y = 0; y < k.y; ++y)
            for (unsigned x = 0; x < k.x; ++x) {
                float *dst = out + y * str.y + x * str.x;
                if (tag == RAW) {
                    copy(dst, p + 1, 4 * k.t);
                    p += 4 * k.t;
                } else
                    for (unsigned t = 0; t < k.t; ++t)
                        copy(dst + t, &value, 4);
            }
        return true;
    }
    bool exact = tag == WORDS;
    bool scaled = eps == 0;
    if (!exact && (len < 9 || (tag & ~PATCHES) != (scaled ? SCALED : PREDICTED)))
        return false;
    float bias = exact ? 0 : readf(p + 1), unit = exact ? 1 : readf(p + 5);
    if (!finite(bias) || !finite(unit) || unit <= 0)
        return false;
    if (scaled && !exact &&
        (unit < 1 || unit > 16777216 || bias < -16777216 || bias > 16777216 ||
         float(int(unit)) != unit || float(int(bias)) != bias))
        return false;
    unsigned header = exact ? 1 : 9;
    Reader r{p + header, len - header};
    Reader patch{nullptr, 0};
    if (tag & PATCHES) {
        unsigned length;
        if (!r.var(length) || !length || !(patch.p = r.take(length)))
            return false;
        patch.n = length;
    }
    struct Record {
        Pass b;
        unsigned gain, model, filter, count;
    } rec[MAX_BANDS];
    unsigned nb = 0;
    Plan plan(k);
    while (exact ? nb < 2 : plan.offset < n) {
        auto dsc = r.take(2);
        if (!dsc || nb == MAX_BANDS)
            return false;
        auto &v = rec[nb++];
        if (exact) {
            if ((dsc[0] & 223) != 192)
                return false;
            v.b = {3, 0, k, 0};
        } else if (!plan.next(dsc[0] >> 6, v.b))
            return false;
        v.gain = (dsc[0] & 31) + 1;
        v.model = dsc[1] & 15;
        v.filter = (dsc[1] >> 4) & 3;
        unsigned key = dsc[1] >> 6;
        if (dsc[0] & 32) {
            unsigned high;
            if (!r.var(high))
                return false;
            key += (high + 1) << 2;
        }
        unsigned extent = v.b.extent.count();
        if (key > extent)
            return false;
        v.count = key ? key - 1 : extent;
        if (v.count ? v.model >= models : (v.model || v.filter))
            return false;
    }
    Stream stream;
    if (!stream.begin(r))
        return false;
    Plan walk(k);
    for (unsigned j = 0; j < nb; ++j) {
        auto &v = rec[j];
        Pass b = v.b;
        if (!exact && !walk.next(v.b.axis, b))
            return false;
        unsigned m = b.extent.count();
        if (v.count) {
            if (!stream.decode(tables[v.model], s.q, m, v.count))
                return false;
            if (v.filter)
                integrate(s.q, m,
                          v.filter == 1   ? 1
                          : v.filter == 2 ? b.extent.t
                                          : b.extent.x * b.extent.t);
        } else
            fill0(s.q, m * 2);
        if (exact) {
            if (!j)
                copy(s.grid, s.q, 2 * n);
            continue;
        }
        Rebuild op{s.q, int(v.gain)};
        visit(k, walk, b, s.grid, op);
    }
    if (!stream.done())
        return false;
    if (exact) {
        unsigned id = 0;
        for (unsigned y = 0; y < k.y; ++y)
            for (unsigned x = 0; x < k.x; ++x) {
                auto dst = out + y * str.y + x * str.x;
                for (unsigned t = 0; t < k.t; ++t, ++id) {
                    u32 word = u16(s.grid[id]) | (u32(u16(s.q[id])) << 16);
                    copy(dst + t, &word, 4);
                }
            }
    } else
        expand_float(k, s.grid, bias, unit, out, str, scaled);
    unsigned prev = 0;
    u32 word = 0;
    while (patch.n) {
        unsigned key, extra = 0;
        if (!patch.var(key) || ((key & 1) && (!patch.var(extra) || !extra)))
            return false;
        if (key & 2) {
            auto literal = patch.take(4);
            if (!literal)
                return false;
            word = read32(literal);
        }
        unsigned at = prev + (key >> 2);
        unsigned end = at + extra + 1;
        if (end > n)
            return false;
        prev = end;
        while (at < end) {
            float *row = out + at / k.t / k.x * str.y + at / k.t % k.x * str.x + at % k.t;
            unsigned m = min_u(k.t - at % k.t, end - at);
            for (unsigned h = 0; h < m; ++h)
                copy(row + h, &word, 4);
            at += m;
        }
    }
    return true;
}
} // namespace GF_NS
