#pragma once
#include "ans.hpp"
#if defined(__AVX2__)
#include <immintrin.h>
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <limits>
#include <memory>
#include <stdexcept>

namespace GF_NS {
using Bytes = std::vector<u8>;
inline void varint(Bytes &b, unsigned v) {
    while (v > 127) {
        b.push_back(u8(v | 128));
        v >>= 7;
    }
    b.push_back(u8(v));
}
inline void add32(Bytes &b, u32 x) {
    size_t pos = b.size();
    b.resize(pos + 4);
    put32(&b[pos], x);
}

struct Pair {
    unsigned bin;
    unsigned extra;
    unsigned width;
};
inline Pair unpack_event(u32 ev, unsigned &ctx) {
    unsigned run = ev >> 16, z = ev & 65535;
    unsigned g = run < 4 ? run : log2i(run) + 2;
    unsigned v = z < 8 ? z : log2i(z) + 5;
    unsigned gb = run < 4 ? 0 : g - 2, vb = z < 8 ? 0 : v - 5;
    unsigned id = ctx * SYMBOLS + g * NV + v;
    ctx = z < 2 ? (run + z >= 2) : z < 6 ? 2 : 3;
    return {id, (run & ((1u << gb) - 1)) | ((z & ((1u << vb) - 1)) << gb), gb + vb};
}

struct Bin {
    u16 id, freq_minus_one;
};
struct Band {
    unsigned axis = 0, gain = 0, filter = 0, model = 0, extent = 0;
    std::vector<u32> events;
    std::vector<Bin> bins;
    double cost = 0;
};
struct Tile {
    Bytes prefix;
    std::vector<Band> bands;
};

// Estimate the number of bits in a band independently of the archive's
// eventual codebooks. The small count correction limits overfitting.
struct Scorer {
    unsigned freq[BINS]{};
    u16 active[BINS];
    u32 events[MAX_N];
    static const float *costs() {
        static const auto logcost = []() {
            // A vector prevents the compiler from embedding a 256 KiB
            // literal array in every native ISA variant.
            std::vector<float> table(MAX_N + 1);
            for (unsigned i = 1; i <= MAX_N; ++i)
                table[i] = float(i * std::log2(double(i)));
            return table;
        }();
        return logcost.data();
    }
    const float *logcost = costs();
    void collect(Band &band, const i16 *q, unsigned n, unsigned stride) {
        band.extent = n;
        unsigned used = 0, ctx = 0, previous = 0, next = 0, width = 0;
        unsigned totals[C]{};
        unsigned emitted = 0;
        auto emit = [&](unsigned i, int v) {
            unsigned run = i - next;
            unsigned sign = v < 0;
            unsigned z = ((mag(v) - 1) << 1) | (sign ^ previous);
            u32 ev = run << 16 | z;
            events[emitted++] = ev;
            ++totals[ctx];
            Pair t = unpack_event(ev, ctx);
            if (!freq[t.bin]++)
                active[used++] = u16(t.bin);
            width += t.width;
            previous = sign;
            next = i + 1;
        };
        unsigned i = 0;
        auto scan = [&](unsigned end, unsigned lag) {
#if defined(__AVX2__)
            for (; i + 32 <= end; i += 32) {
                auto load = [](const i16 *p) {
                    return _mm256_loadu_si256(reinterpret_cast<const __m256i *>(p));
                };
                auto a = load(q + i), b = load(q + i + 16);
                if (lag) {
                    a = _mm256_sub_epi16(a, load(q + i - lag));
                    b = _mm256_sub_epi16(b, load(q + i - lag + 16));
                }
                auto packed = _mm256_permute4x64_epi64(_mm256_packs_epi16(a, b), 0xd8);
                unsigned mask =
                    ~unsigned(_mm256_movemask_epi8(_mm256_cmpeq_epi8(packed, _mm256_setzero_si256())));
                while (mask) {
                    unsigned j = i + __builtin_ctz(mask);
                    emit(j, lag ? i16(q[j] - q[j - lag]) : q[j]);
                    mask &= mask - 1;
                }
            }
#endif
            for (; i < end; i++) {
                int v = lag ? i16(q[i] - q[i - lag]) : q[i];
                if (v)
                    emit(i, v);
            }
        };
        if (stride)
            scan(std::min(stride, n), 0);
        scan(n, stride);
        band.events.assign(events, events + emitted);
        double cost = width + used * 0.9;
        for (auto x : totals)
            cost += logcost[x];
        band.bins.resize(used);
        for (unsigned i = 0; i < used; ++i) {
            auto k = active[i];
            cost -= logcost[freq[k]];
            band.bins[i] = {k, u16(freq[k] - 1)};
            freq[k] = 0;
        }
        band.cost = cost;
    }
};

struct Symbol {
    u16 cut, offset;
    u8 shift;
};
struct EncoderTable {
    Symbol sym[BINS]{};
    // Fit a discrete positive probability only to bins the cluster uses.
    // Each normalized context has exactly L slots.
    void fit(Bytes &dst, const u64 *counts) {
        for (unsigned ctx = 0; ctx < C; ++ctx) {
            auto h = counts + ctx * SYMBOLS;
            u64 sum = 0;
            unsigned f[SYMBOLS]{};
            double remainder[SYMBOLS];
            for (unsigned k = 0; k < SYMBOLS; ++k)
                sum += h[k];
            if (!sum)
                f[0] = L;
            else {
                double scale = double(L) / double(sum);
                for (int iter = 0; iter < 4; ++iter) {
                    u64 mass = 0;
                    unsigned reserved = 0;
                    for (unsigned k = 0; k < SYMBOLS; ++k)
                        if (h[k]) {
                            if (scale * h[k] < 1)
                                ++reserved;
                            else
                                mass += h[k];
                        }
                    scale = double(L - reserved) / double(mass);
                }
                unsigned n = 0;
                for (unsigned k = 0; k < SYMBOLS; ++k)
                    if (h[k]) {
                        double a = scale * h[k];
                        f[k] = max_u(1, unsigned(a + 0.5));
                        n += f[k];
                        remainder[k] = a - f[k];
                    }
                while (n != L) {
                    bool inc = n < L;
                    unsigned winner = 0;
                    double best = -1.e30;
                    for (unsigned k = 0; k < SYMBOLS; ++k)
                        if (f[k] > (inc ? 0u : 1u)) {
                            double d = inc ? remainder[k] : -remainder[k];
                            if (d > best) {
                                best = d;
                                winner = k;
                            }
                        }
                    int step = inc ? 1 : -1;
                    f[winner] += step;
                    remainder[winner] -= step;
                    n += step;
                }
            }
            unsigned start = 0, prev = 0;
            for (unsigned k = 0; k < SYMBOLS; ++k)
                if (f[k]) {
                    varint(dst, k - prev);
                    varint(dst, f[k]);
                    prev = k + 1;
                    unsigned shift = B - log2i(f[k]);
                    sym[ctx * SYMBOLS + k] = {u16(f[k] << shift), u16((start + L - f[k]) & (L - 1)),
                                              u8(shift)};
                    start += f[k];
                }
        }
    }
};

struct Book {
    unsigned size = 0;
    std::vector<EncoderTable> tables;
    using Histogram = std::array<u64, BINS>;
    struct Price {
        unsigned p[BINS][MODELS];
    };

    void learn(std::vector<Tile> &tiles, Bytes &out, unsigned rounds) {
        std::vector<Band *> packets;
        size_t events = 0;
        for (auto &tile : tiles)
            for (auto &b : tile.bands)
                if (!b.events.empty()) {
                    packets.push_back(&b);
                    events += b.events.size();
                }
        if (!events)
            return;
        size = min_u(MODELS,
                     min_u(unsigned(packets.size()), 1 + unsigned(std::sqrt(double(events) / 32000))));
        // Initialize by weighted quantiles of bits per event. A narrow
        // distribution still gets a full set of useful starting models.
        std::array<u64, 1024> density{};
        auto slot = [](Band *b) { return min_u(1023, unsigned(b->cost * 32. / b->events.size())); };
        for (Band *b : packets)
            density[slot(b)] += b->events.size();
        std::array<unsigned, 1024> anchor{};
        u64 cumulative = 0;
        for (unsigned i = 0; i < 1024; ++i) {
            anchor[i] = min_u(size - 1, unsigned((cumulative + density[i] / 2) * size / events));
            cumulative += density[i];
        }
        std::vector<Histogram> hist(size);
        std::unique_ptr<Price> price(size > 1 ? new Price : nullptr);
        for (unsigned iter = 0; iter <= rounds; ++iter) {
            for (auto &h : hist)
                h.fill(0);
            for (Band *b : packets) {
                if (iter == 0) {
                    b->model = anchor[slot(b)];
                } else if (size > 1) {
                    unsigned cost[MODELS]{};
                    for (Bin f : b->bins) {
                        const unsigned *p = price->p[f.id];
                        for (unsigned m = 0; m < size; ++m)
                            cost[m] += (1 + f.freq_minus_one) * p[m];
                    }
                    b->model = unsigned(std::min_element(cost, cost + size) - cost);
                }
                auto &h = hist[b->model];
                for (Bin f : b->bins)
                    h[f.id] += 1 + f.freq_minus_one;
            }
            if (iter == rounds || size == 1)
                break;
            for (unsigned m = 0; m < size; ++m)
                for (unsigned ctx = 0; ctx < C; ++ctx) {
                    u64 total = 0;
                    for (unsigned k = ctx * SYMBOLS; k < (ctx + 1) * SYMBOLS; ++k)
                        total += hist[m][k];
                    double logtotal = std::log2(double(total) + .08 * SYMBOLS);
                    for (unsigned k = ctx * SYMBOLS; k < (ctx + 1) * SYMBOLS; ++k) {
                        auto bits = logtotal - std::log2(double(hist[m][k]) + .08);
                        price->p[k][m] = unsigned(bits * 256 + .5);
                    }
                }
        }
        tables.resize(size);
        for (unsigned m = 0; m < size; ++m)
            tables[m].fit(out, hist[m].data());
    }
};

// Symbols are consumed forward by the reader. Build their state chain
// backwards and emit the bypass bits in the same word as the state bits.
struct ReverseBits {
    std::vector<u8> bytes;
    unsigned pending = 0;
    u64 bits = 0;
    void push(unsigned &state, const Symbol &sym, unsigned extra, unsigned width) {
        unsigned x = state + L;
        unsigned n = unsigned(sym.shift) - (x < sym.cut);
        state = ((sym.offset + (x >> n)) * SPREAD) & (L - 1);
        bits = (bits << (n + width)) | (u64(extra) << n) | (x & ((1u << n) - 1));
        pending += n + width;
        while (pending >= 8) {
            pending -= 8;
            bytes.push_back(u8(bits >> pending));
        }
    }

    unsigned finish() {
        unsigned pad = (8 - pending) & 7;
        if (pending)
            bytes.push_back(u8(bits << pad));
        return pad;
    }
};
inline void code_tile(Tile &tile, const Book &book) {
    if (tile.bands.empty())
        return;
    ReverseBits sink;
    unsigned state[LANES]{};
    auto &out = tile.prefix;
    for (auto &b : tile.bands) {
        // Give the dense case and counts 0, 1 and 2 a two-byte record.
        unsigned key = b.events.size() == b.extent ? 0 : unsigned(b.events.size()) + 1;
        out.push_back(u8((b.axis << 6) | (key >= 4 ? 32 : 0) | (b.gain - 1)));
        out.push_back(u8((key << 6) | (b.filter << 4) | b.model));
        if (key >= 4)
            varint(out, (key >> 2) - 1);
    }
    for (auto it = tile.bands.rbegin(); it != tile.bands.rend(); ++it) {
        Band &b = *it;
        if (b.events.empty())
            continue;
        auto table = book.tables[b.model].sym;
        for (size_t j = b.events.size(); j; --j) {
            unsigned ctx = 0;
            if (j > 1) {
                unsigned prev = b.events[j - 2], v = prev & 65535;
                ctx = v < 2 ? ((prev >> 16) + v >= 2) : v < 6 ? 2 : 3;
            }
            auto x = unpack_event(b.events[j - 1], ctx);
            unsigned lane = unsigned(j - 1) % LANES;
            sink.push(state[lane], table[x.bin], x.extra, x.width);
        }
    }
    auto pad = sink.finish();
    unsigned seed = state[0] | (pad << B);
    out.push_back(u8(seed));
    out.push_back(u8(seed >> 8));
    out.push_back(u8(state[1]));
    out.push_back(u8(state[1] >> 8));
    out.insert(out.end(), sink.bytes.rbegin(), sink.bytes.rend());
    tile.bands.clear();
}
} // namespace GF_NS
