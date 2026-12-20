#pragma once
#include "file.hpp"
#include "learn.hpp"
#include "parallel.hpp"

namespace GF_NS {
struct Style {
    int advance;
    bool x_first;
    int medium;
    int fine;
    int coarse;
    int policy;
    int time_extra;
};
struct Quantize {
    i16 *q, *grid;
    const float *target;
    int gain;
    float inv;
    int policy;
    float tol;
    const u8 *mask;
    void point(i16 *dst, int pred) {
        if (mask && mask[dst - grid]) {
            *dst = i16(pred);
            *q++ = 0;
            return;
        }
        float raw = (target[dst - grid] - float(pred)) * inv;
        int v = int(raw + std::copysign(.5f, raw));
        *dst = i16(pred + v * gain);
        *q++ = i16(v);
    }
    int nearest(float v) const { return int(v * inv + std::copysign(.5f, v)); }

    // When the lattice spacing is smaller than twice the error limit,
    // adjacent admissible intervals overlap. The encoder can change a
    // coefficient without signalling a change to the reconstruction rule.
    void greedy(const float *r, unsigned n) {
        int v = 0;
        float level = 0;
        for (unsigned i = 0; i < n; ++i) {
            if (std::abs(r[i] - level) > tol) {
                v = std::abs(r[i]) <= tol ? 0 : nearest(r[i]);
                level = float(v * gain);
            }
            q[i] = i16(v);
        }
    }
    // The next point independently decides the preferred value and an
    // optional alternative. Only the final equality test is sequential.
    void anticipate(const float *r, unsigned n) {
        alignas(64) int first[MAX_D], other[MAX_D];
        const float bound = 0.25f * tol * tol;
        for (unsigned i = 0; i < n; ++i) {
            int a = nearest(r[i]);
            float diff = r[i] - float(a * gain);
            int step = 2 * int(diff > 0) - 1;
            int b = a + step;
            float err = r[i] - float(b * gain);
            int valid = std::abs(err) <= tol;
            int tie = (b == 0) & (diff * diff + bound > err * err);
            int next =
                int(std::abs(r[i + 1] - a * gain) > tol) - int(std::abs(r[i + 1] - b * gain) > tol);
            // d = -1 or 2 forces a choice. At 0 or 1 keep the
            // previous level when possible, otherwise use the favorite.
            int d = valid * (next + tie + 1) - 1;
            first[i] = a + int(d > 0) * step;
            other[i] = a + int((d & 1) == 0) * step;
        }
        int prev = 0;
        for (unsigned i = 0; i < n; ++i) {
            prev = prev == other[i] ? prev : first[i];
            q[i] = i16(prev);
        }
    }
    // Exact shortest path over the nearest two admissible levels, with
    // penalties for a level change and for leaving the zero level.
    void trellis(const float *r, unsigned n) {
        alignas(64) int a[MAX_D], b[MAX_D];
        alignas(64) float penalty[MAX_D];
        u8 path[MAX_D][2];
        const float jump = 1.5f * tol * tol, nz = .25f * tol * tol;
        for (unsigned i = 0; i < n; ++i) {
            int v = nearest(r[i]);
            float diff = r[i] - v * gain;
            int alt = v + 2 * int(diff > 0) - 1;
            float diffb = r[i] - alt * gain;
            a[i] = v;
            b[i] = std::abs(diffb) <= tol ? alt : v;
            penalty[i] = diffb * diffb - diff * diff + nz * ((alt != 0) - (v != 0));
            q[i] = i16(v);
        }
        // A point with one admissible value separates two independent paths.
        for (unsigned i = 0; i < n;) {
            if (a[i] == b[i]) {
                ++i;
                continue;
            }
            unsigned h = i;
            int l0 = i ? a[i - 1] : 0, l1 = l0;
            float d = 0;
            do {
                int v0 = a[i], v1 = b[i];
                float p0 = l0 != v0 ? jump : 0;
                float p1 = l0 != v1 ? jump : 0;
                float r0 = d + (l1 != v0 ? jump : 0);
                float r1 = d + (l1 != v1 ? jump : 0);
                path[i][0] = u8(p0 > r0);
                path[i][1] = u8(p1 > r1);
                d = (std::min(p1, r1) - std::min(p0, r0)) + penalty[i];
                l0 = v0;
                l1 = v1;
                ++i;
            } while (i < n && a[i] != b[i]);
            if (i < n)
                d += jump * ((a[i] != l1) - (a[i] != l0));
            unsigned take = d < 0;
            for (unsigned j = i; j > h;) {
                --j;
                q[j] = i16(take ? b[j] : a[j]);
                take = path[j][take];
            }
        }
    }
    template <unsigned K> void row(i16 *dst, const Stencil &z, unsigned width, unsigned n) {
        if (!n)
            return;
        if (mask && mask[dst - grid]) {
            for (unsigned j = 0; j < n; ++j)
                dst[j] = i16(z.eval<K>(dst + j, width));
            fill0(q, n * 2);
            q += n;
            return;
        }
        if (!policy) {
            for (unsigned j = 0; j < n; ++j)
                point(dst + j, z.eval<K>(dst + j, width));
            return;
        }
        alignas(64) float residual[MAX_D + 1];
        const auto src = target + (dst - grid);
        for (unsigned j = 0; j < n; ++j) {
            dst[j] = i16(z.eval<K>(dst + j, width));
            residual[j] = src[j] - float(dst[j]);
        }
        if (policy == 1)
            greedy(residual, n);
        else if (policy == 2) {
            residual[n] = residual[n - 1];
            anticipate(residual, n);
        } else
            trellis(residual, n);
        for (unsigned j = 0; j < n; ++j)
            dst[j] = i16(dst[j] + gain * q[j]);
        q += n;
    }
    void line(i16 *dst, const Stencil &z, unsigned w, unsigned n) {
        if (z.kind == 1)
            row<1>(dst, z, w, n);
        else if (z.kind == 0)
            row<0>(dst, z, w, n);
        else
            row<2>(dst, z, w, n);
    }
};
struct Encoder {
    // Work arrays are populated before use. Avoid clearing the whole
    // allocation for every worker or tiny archive.
    Encoder() {}
    Scratch s;
    Scorer score;
    alignas(64) float source[MAX_N], target[MAX_N];
    unsigned shift = 0;
    float unit = 0, bias = 0;
    u8 mask[MAX_N];
    bool marked = false;
    Bytes runs;
    void make_mask(Shape d, float eps, unsigned bad) {
        marked = false;
        if (d.t < 4)
            return;
        unsigned n = d.count();
        unsigned blanks = 0;
        for (unsigned i = 0; i < n; i += d.t) {
            bool zero = std::abs(source[i]) <= eps;
            if (zero) {
                for (unsigned h = i + 1; h < i + d.t && zero; ++h)
                    zero = std::abs(source[h]) <= eps;
            }
            bool missing = bad && !finite(source[i]);
            if (missing) {
                for (unsigned h = i + 1; h < i + d.t && missing; ++h)
                    missing = !finite(source[h]);
            }
            std::fill(mask + i, mask + i + d.t, u8(missing ? 2 : zero ? 1 : 0));
            blanks += (zero || missing) ? d.t : 0;
        }
        marked = blanks >= n / 64 + 1;
    }

    void read(const Layout &l, unsigned i, const float *input) {
        Shape d = l.shape(i);
        const float *in = input + l.start(i);
        float *dst = source;
        for (unsigned y = 0; y < d.y; ++y)
            for (unsigned x = 0; x < d.x; ++x) {
                copy(dst, in + (size_t(y) * l.d.x + x) * l.d.t, d.t * 4);
                dst += d.t;
            }
    }
    static void raw(Tile &dst, const float *in, unsigned n) {
        dst.bands.clear();
        dst.prefix.resize(4 * n + 1);
        dst.prefix[0] = RAW;
        copy(dst.prefix.data() + 1, in, 4 * n);
    }
    void choose(Band &best, Shape extent, int filters) {
        unsigned n = extent.count();
        score.collect(best, s.q, n, 0);
        if (n < 16 || best.events.empty())
            return;
        Band alt;
        for (int f = 1; f <= filters; ++f) {
            unsigned stride = f == 1 ? 1 : (f == 2 ? extent.t : extent.t * extent.x);
            if (stride >= n || (f > 1 && stride == 1) || (f == 3 && extent.x == 1))
                continue;
            score.collect(alt, s.q, n, stride);
            if (alt.cost < best.cost) {
                alt.filter = unsigned(f);
                std::swap(alt, best);
            }
        }
    }
    // Reuse the same transform filters and entropy machinery on low/high
    // words. No floating point operations touch the stored bit patterns.
    void exact(Tile &dst, Shape d) {
        dst.prefix.push_back(WORDS);
        double bits = 0;
        for (unsigned k = 0; k < 2; ++k) {
            for (unsigned i = 0; i < d.count(); ++i)
                s.q[i] = i16(as_word(source[i]) >> (k * 16));
            auto &band = dst.bands.emplace_back();
            choose(band, d, 3);
            band.axis = 3;
            band.gain = 1;
            bits += band.cost;
        }
        if (bits + 80 >= d.count() * 32)
            raw(dst, source, d.count());
    }
    // Some files are an integer measurement divided by a scale and
    // rounded to Float32. Recover that integer only after checking the
    // exact binary32 division for every finite, nonzero input.
    bool lift(unsigned n) {
        if (n < 32)
            return false;
        static constexpr unsigned scales[] = {
            1,    2,    3,    4,    5,    8,    10,    12,    16,    20,    24,     25,     32,   40,
            50,   60,   64,   100,  120,  128,  200,   250,   256,   360,   500,    512,    1000, 1024,
            2000, 2048, 3600, 4096, 5000, 8192, 10000, 16384, 32768, 65536, 100000, 1000000};
        float low = std::numeric_limits<float>::max(), high = -low;
        unsigned ordinary = 0;
        for (unsigned j = 0; j < n; ++j) {
            float v = source[j];
            if (finite(v)) {
                low = std::min(low, v);
                high = std::max(high, v);
                ++ordinary;
            }
        }
        if (!ordinary)
            return false;
        for (unsigned divisor : scales) {
            double factor = divisor;
            if ((double(high) - low) * factor > 65536.0 ||
                std::max(std::abs(double(low)), std::abs(double(high))) * factor > 16777216.0)
                break;
            auto numerator = [&](float v) {
                return int(double(v) * factor + std::copysign(.5, double(v)));
            };
            int a = numerator(low), b = numerator(high);
            if (b - a > 65535)
                break;
            if (float(a) / float(divisor) != low || float(b) / float(divisor) != high)
                continue;
            int center = (a >= -32768 && b <= 32767) ? 0 : a + (b - a + 1) / 2;
            int last = 0;
            unsigned i = 0;
            for (; i < n; ++i) {
                float v = source[i];
                if (finite(v)) {
                    int q = numerator(v);
                    if (float(q) / float(divisor) != v)
                        break;
                    last = q - center;
                }
                target[i] = float(last);
            }
            if (i == n) {
                bias = float(center);
                unit = float(divisor);
                shift = 0;
                marked = false;
                return true;
            }
        }
        return false;
    }
    static bool within(float a, float b, double delta, float eps) {
        // With binary32 inputs only an opposite-signed tiny addend at the
        // exact limit can disappear when the difference rounds to binary64.
        if (std::abs(delta) < eps)
            return true;
        if (std::abs(delta) != eps)
            return false;
        return std::signbit(a) == std::signbit(b) || a == 0 || b == 0 ||
               (std::abs(a) < eps && std::abs(b) < eps);
    }
    bool prepare(Tile &dst, Shape d, float eps) {
        unsigned n = d.count();
        u32 first = as_word(source[0]);
        unsigned j = 1;
        while (j < n && as_word(source[j]) == first)
            ++j;
        if (j == n) {
            if (first) {
                dst.prefix.push_back(CONSTANT);
                add32(dst.prefix, first);
            }
            return false;
        }
        if (eps == 0) {
            if (lift(n))
                return true;
            exact(dst, d);
            return false;
        }
        float lo = std::numeric_limits<float>::max(), hi = -lo;
        unsigned bad = 0;
        for (unsigned k = 0; k < n; ++k) {
            float v = source[k];
            if (finite(v)) {
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            } else
                ++bad;
        }
        make_mask(d, eps, bad);
        if (bad == n) {
            exact(dst, d);
            return false;
        }
        if (!bad && double(hi) - lo <= double(eps) * 2) {
            float mid = float((double(hi) + lo) * .5);
            if (within(mid, hi, double(mid) - hi, eps) && within(mid, lo, double(mid) - lo, eps)) {
                if (mid != 0) {
                    dst.prefix.push_back(CONSTANT);
                    add32(dst.prefix, as_word(mid));
                }
                return false;
            }
        }
        double peak = std::max(std::abs(double(lo)), std::abs(double(hi)));
        bias = peak <= 700 * double(eps) ? 0 : float((double(hi) + lo) * .5);
        double radius = std::max(double(hi) - bias, double(bias) - lo);
        for (shift = 0; shift <= 4 && radius > 750 * double(eps) * (1u << shift); ++shift) {
        }
        if (shift > 4) {
            exact(dst, d);
            return false;
        }
        double guard = (as_word(eps) & 0x7fffffu) || bias != 0 ? 0.99998 : 1.;
        unit = float(guard * double(eps) * double(1u << shift) / 16.);
        if (unit <= 0) {
            exact(dst, d);
            return false;
        }
        float inv = 1.f / unit;
        if (!finite(inv) || unit <= 0 || radius * double(inv) > 14000) {
            exact(dst, d);
            return false;
        }
        if (!bad) {
            for (unsigned k = 0; k < n; ++k)
                target[k] = (source[k] - bias) * inv;
        } else {
            float last = 0;
            for (unsigned k = 0; k < n; ++k) {
                if (finite(source[k]))
                    last = (source[k] - bias) * inv;
                target[k] = last;
            }
        }
        return true;
    }
    template <bool scaled = false>
    double candidate(Tile &out, Shape d, float eps, Style style, int effort) {
        out.bands.clear();
        out.prefix.clear();
        Plan p(d);
        double cost = 0;
        auto pass = [&](unsigned ax) {
            Pass b;
            if (!p.next(ax, b))
                throw std::logic_error("invalid schedule");
            int gain = ax == 3 || b.step >= 4 ? style.coarse : b.step == 2 ? style.medium : style.fine;
            if (ax == 2)
                gain = std::min(32, gain + style.time_extra);
            gain = scaled ? 1 : std::max(1, gain >> shift);
            Quantize quant{s.q,
                           s.grid,
                           target,
                           gain,
                           1.f / gain,
                           scaled ? 0 : style.policy,
                           16.f / (1u << shift),
                           marked ? mask : nullptr};
            visit(d, p, b, s.grid, quant);
            Band &best = out.bands.emplace_back();
            choose(best, b.extent, effort + 1);
            best.axis = ax;
            best.gain = unsigned(gain);
            cost += best.cost;
        };
        pass(3);
        for (int w = 16; w > 0; --w) {
            for (unsigned ax : {2u, unsigned(style.x_first), unsigned(!style.x_first)}) {
                unsigned stride = p.a[ax].stride;
                if (stride > 1 && int(log2i(stride)) + (ax == 2 ? style.advance : 0) == w)
                    pass(ax);
            }
        }
        if (p.offset != d.count())
            throw std::logic_error("incomplete schedule");
        out.prefix.push_back(scaled ? SCALED : PREDICTED);
        add32(out.prefix, as_word(bias));
        add32(out.prefix, as_word(unit));
        double sse = 0;
        unsigned np = 0;
        auto value = [&](unsigned i) {
            return scaled ? (bias + float(s.grid[i])) / unit : bias + float(s.grid[i]) * unit;
        };
        auto admissible = [&](float f, float v, double err) {
            return scaled ? as_word(f) == as_word(v) : within(f, v, err, eps);
        };
        unsigned n = d.count();
        if (!marked) {
            for (unsigned i = 0; i < n; ++i) {
                float f = value(i);
                double err = double(f) - double(source[i]);
                if (admissible(f, source[i], err))
                    sse += err * err;
                else
                    ++np;
            }
        }
        if (np || marked) {
            runs.clear();
            unsigned previous = 0;
            u32 word = 0;
            for (unsigned i = 0; i < n;) {
                unsigned start = i;
                bool zero = marked && mask[i] == 1;
                float f = zero ? 0 : value(i);
                if (!zero && admissible(f, source[i], double(f) - double(source[i]))) {
                    if (marked) {
                        double e = double(f) - source[i];
                        sse += e * e;
                    }
                    ++i;
                    continue;
                }
                u32 v = zero ? 0 : as_word(source[i]);
                ++i;
                if (zero) {
                    while (i < n && mask[i] == 1)
                        ++i;
                    for (unsigned j = start; j < i; ++j)
                        sse += double(source[j]) * source[j];
                } else {
                    while (i < n && (!marked || mask[i] != 1) && as_word(source[i]) == v)
                        ++i;
                }
                varint(runs,
                       ((start - previous) << 2) | (unsigned(v != word) << 1) | unsigned(i - start > 1));
                if (i - start > 1)
                    varint(runs, i - start - 1);
                if (v != word)
                    add32(runs, v);
                word = v;
                previous = i;
            }
            if (!runs.empty()) {
                out.prefix[0] |= PATCHES;
                varint(out.prefix, unsigned(runs.size()));
                out.prefix.insert(out.prefix.end(), runs.begin(), runs.end());
            }
        }
        return cost + 8 * out.prefix.size() + (scaled ? 0 : 0.35 * sse / (double(eps) * eps));
    }
    void encode(Tile &result, const Layout &l, unsigned i, const float *input, int effort) {
        read(l, i, input);
        Shape d = l.shape(i);
        if (!prepare(result, d, l.eps))
            return;
        if (l.eps == 0) {
            const Style integer[] = {{1, false, 1, 1, 1, 0, 0},
                                     {0, false, 1, 1, 1, 0, 0},
                                     {1, true, 1, 1, 1, 0, 0},
                                     {3, false, 1, 1, 1, 0, 0}};
            double best = candidate<true>(result, d, 0, integer[0], effort);
            if (effort == 2) {
                Tile trial;
                for (unsigned j = 1; j < 4; ++j) {
                    double v = candidate<true>(trial, d, 0, integer[j], effort);
                    if (v < best) {
                        best = v;
                        std::swap(result, trial);
                    }
                }
            }
            return;
        }
        const Style styles[] = {{1, false, 24, 28, 16, 1, 4}, {1, false, 24, 26, 16, 2, 6},
                                {1, false, 22, 24, 16, 3, 8}, {2, false, 20, 20, 10, 3, 0},
                                {1, true, 28, 28, 16, 3, 4},  {1, false, 24, 28, 22, 3, 0},
                                {1, false, 16, 28, 16, 3, 4}, {7, false, 24, 28, 28, 3, 12}};
        double best = std::numeric_limits<double>::max();
        Tile tmp;
        for (int j = effort == 0   ? 0
                     : effort == 1 ? 1
                                   : 2;
             j < (effort == 0   ? 1
                  : effort == 1 ? 2
                                : 8);
             ++j) {
            double v = candidate(tmp, d, l.eps, styles[j], effort);
            if (v < best) {
                best = v;
                std::swap(tmp, result);
            }
        }
    }
};

inline Bytes encode_file(const Layout &l, const float *input, int effort, unsigned jobs) {
    std::vector<Tile> tiles(l.count);
    parallel(l.count, jobs, [&](auto next) {
        auto enc = std::make_unique<Encoder>();
        for (unsigned i = next(); i < l.count; i = next())
            enc->encode(tiles[i], l, i, input, effort);
    });
    Bytes out(l.directory_end());
    Book book;
    book.learn(tiles, out, effort == 0 ? 2 : effort == 1 ? 5 : 12);
    unsigned size = unsigned(out.size());
    parallel(l.count, jobs, [&](auto next) {
        std::unique_ptr<Encoder> enc;
        for (unsigned i = next(); i < l.count; i = next()) {
            auto &tile = tiles[i];
            code_tile(tile, book);
            unsigned n = l.shape(i).count();
            if (tile.prefix.size() > 1 + 4 * n) {
                if (!enc)
                    enc = std::make_unique<Encoder>();
                enc->read(l, i, input);
                enc->raw(tile, enc->source, n);
            }
        }
    });
    u64 bytes = size;
    for (const auto &tile : tiles)
        bytes += tile.prefix.size();
    // Include the codebooks in the fallback decision, especially for
    // tiny files. Never grow beyond a raw tiled file plus its directory.
    if (bytes > l.directory_end() + 4 * l.elements() + l.count) {
        auto enc = std::make_unique<Encoder>();
        size = l.directory_end();
        book.size = 0;
        bytes = size;
        for (unsigned i = 0; i < l.count; ++i) {
            enc->read(l, i, input);
            enc->raw(tiles[i], enc->source, l.shape(i).count());
            bytes += tiles[i].prefix.size();
        }
    }
    if (bytes > SIZE_MAX)
        throw std::bad_alloc();
    out.resize(size_t(bytes));
    u8 *data = out.data();
    copy(data, "GridFurl", 8);
    data[8] = 1;
    data[9] = u8(l.rank);
    data[10] = u8(book.size);
    put32(data + 12, l.d.y);
    put32(data + 16, l.d.x);
    put32(data + 20, l.d.t);
    data[24] = u8(l.tile.y - 1);
    data[25] = u8(l.tile.x - 1);
    data[26] = u8(l.tile.t - 1);
    put32(data + 28, as_word(l.eps));
    put32(data + 32, l.count);
    put32(data + 36, size);
    put64(data + 40, bytes);
    size_t current = size, page_start = size;
    for (unsigned i = 0; i < l.count; ++i) {
        if (i % PAGE == 0) {
            page_start = current;
            put64(data + HEADER + 8 * (i / PAGE), current);
        }
        auto &chunk = tiles[i].prefix;
        if (!chunk.empty())
            copy(data + current, chunk.data(), chunk.size());
        current += chunk.size();
        u8 *at = data + HEADER + 8 * l.pages() + 8 * i;
        put32(at, u32(current - page_start));
        put32(at + 4, crc(chunk.data(), chunk.size()));
    }
    put32(data + 56, crc(data + HEADER, size - HEADER));
    put32(data + 60, crc(data, 60));
    return out;
}
} // namespace GF_NS
