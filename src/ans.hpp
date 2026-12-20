#pragma once
#include "base.hpp"

namespace GF_NS {
// Four contexts per probability model. Each symbol covers a zero run
// followed by one nonzero signed integer. Sign is relative to the preceding
// event. Short pairs are exact, longer pairs carry their low bits inline.
constexpr unsigned B = 11, L = 1u << B, C = 4, MODELS = 16;
constexpr unsigned NV = 21, NG = 18, SYMBOLS = NV * NG, BINS = C * SYMBOLS;
constexpr unsigned SPREAD = (L >> 1) + (L >> 3) + 3;

struct Reader {
    const u8 *p;
    size_t n;
    const u8 *take(size_t amount) {
        if (n < amount)
            return nullptr;
        auto a = p;
        p += amount;
        n -= amount;
        return a;
    }
    bool var(unsigned &v) {
        v = 0;
        for (unsigned k = 0; k <= 14 && n; k += 7) {
            unsigned t = *p++;
            --n;
            v |= (t & 127u) << k;
            if (t < 128)
                return !k || t;
        }
        return false;
    }
};
struct Entry {
    u32 control;
    u16 gap;
    u16 value;
};
struct Model {
    Entry lut[C * L];
    bool load(Reader &r) {
        for (unsigned ctx = 0; ctx < C; ++ctx) {
            unsigned first = 0, sym = 0;
            while (first < L) {
                unsigned skip, f;
                if (!r.var(skip) || (sym += skip) >= SYMBOLS || !r.var(f) || !f || f > L - first)
                    return false;
                unsigned g = sym / NV, z = sym % NV;
                unsigned gb = g < 4 ? 0 : g - 2, vb = z < 8 ? 0 : z - 5;
                unsigned run = gb ? 1u << gb : g, value = vb ? 1u << vb : z;
                unsigned next = z < 2 ? (g + z >= 2) : z < 6 ? 2 : 3;
                for (unsigned j = 0; j < f; ++j) {
                    unsigned x = f + j, bits = B - log2i(x);
                    unsigned base = (x << bits) - L;
                    u32 ctl = base | (next << B) | (bits << 13) | (gb << 17) | (vb << 21) |
                              ((bits + gb + vb) << 25);
                    lut[ctx * L + ((first + j) * SPREAD & (L - 1))] = {ctl, u16(run), u16(value)};
                }
                first += f;
                ++sym;
            }
        }
        return true;
    }
};

// Two interleaved states share one bit cursor. The next context comes
// from the preceding symbol, not from the previous use of that lane.
constexpr unsigned LANES = 2;
struct Stream {
    const u8 *p;
    unsigned limit, bit;
    unsigned state[LANES];

    bool begin(Reader &r) {
        auto seeds = r.take(4);
        if (!seeds || r.n > 4 * MAX_N)
            return false;
        unsigned v = read16(seeds);
        state[0] = v & (L - 1);
        state[1] = read16(seeds + 2);
        bit = v >> B;
        limit = unsigned(r.n) * 8;
        p = r.p;
        return state[1] < L && bit < 8 && bit <= limit && (!bit || !(*p & ((1u << bit) - 1)));
    }
    bool done() const { return bit == limit && !(state[0] | state[1]); }

    template <bool whole> u64 peek(unsigned pos) const {
        unsigned byte = pos >> 3;
        u64 word = 0;
        if (whole || byte + 8 <= limit / 8)
            word = read64(p + byte);
        else
            for (unsigned i = byte; i < limit / 8; ++i)
                word |= u64(p[i]) << ((i - byte) * 8);
        return word >> (pos & 7);
    }
    static inline unsigned extract(Entry e, u64 word, unsigned &state, unsigned &run) {
        unsigned c = e.control;
        unsigned k = c >> 13 & 15, gb = c >> 17 & 15, vb = c >> 21 & 15;
        state = (c & (L - 1)) | (unsigned(word) & ((1u << k) - 1));
        unsigned extra = unsigned(word >> k);
        run = e.gap + (extra & ((1u << gb) - 1));
        return e.value + ((extra >> gb) & ((1u << vb) - 1));
    }
    static inline i16 value(unsigned z) { return i16(int(1 + (z >> 1)) * (1 - 2 * int(z & 1))); }
    bool decode(const Model &m, i16 *q, unsigned n, unsigned count) {
        fill0(q, 2 * n);
        constexpr unsigned mask = (C - 1) * L;
        unsigned i = 0, prev = 0, ctx = 0, b = bit;
#ifndef __wasm__
        // At most B+15+15 bits per symbol. With that plus 64 bits
        // available both unaligned loads are entirely within the tile.
        unsigned s0 = state[0], s1 = state[1];
        while (count >= 2 && b + (B + 30 + 64) <= limit) {
            Entry first = m.lut[s0 | ctx];
            Entry second = m.lut[s1 | (first.control & mask)];
            unsigned b1 = b + (first.control >> 25), g0, g1;
            unsigned z0 = extract(first, peek<true>(b), s0, g0) ^ prev;
            unsigned z1 = extract(second, peek<true>(b1), s1, g1) ^ (z0 & 1);
            unsigned j = i + g0;
            i = j + g1 + 2;
            if (i > n)
                return false;
            q[j] = value(z0);
            q[i - 1] = value(z1);
            prev = z1 & 1;
            ctx = second.control & mask;
            b = b1 + (second.control >> 25);
            count -= 2;
        }
        state[0] = s0;
        state[1] = s1;
#endif
        for (unsigned j = 0; j < count; ++j) {
            unsigned &s = state[j & 1];
            Entry e = m.lut[s | ctx];
            unsigned run;
            unsigned z = extract(e, peek<false>(b), s, run) ^ prev;
            ctx = e.control & mask;
            i += run;
            b += e.control >> 25;
            if (i >= n || b > limit)
                return false;
            prev = z & 1;
            q[i++] = value(z);
        }
        bit = b;
        return true;
    }
};
} // namespace GF_NS
