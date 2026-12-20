#pragma once
#include "base.hpp"

namespace GF_NS {
// Each pass inserts the odd multiples of the new stride. The physical
// endpoints are always present. No extrapolation or padded cells.
struct Axis {
    unsigned end, stride, count;
    explicit Axis(unsigned n)
        : end(n - 1), stride(1u << bitlen(n > 1 ? n - 2 : 0)), count(1 + (n > 1)) {}
    unsigned pos(unsigned i) const { return min_u(i * stride, end); }
};
struct Pass {
    unsigned axis, step;
    Shape extent;
    unsigned start;
};
struct Plan {
    Axis a[3];
    unsigned offset = 0;
    explicit Plan(Shape d) : a{Axis(d.y), Axis(d.x), Axis(d.t)} {}
    bool next(unsigned axis, Pass &p) {
        p = {axis, 0, {a[0].count, a[1].count, a[2].count}, offset};
        if (axis < 3) {
            if (!offset)
                return false;
            auto &b = a[axis];
            if (b.stride == 1)
                return false;
            b.stride >>= 1;
            p.step = b.stride;
            unsigned added = (b.end + b.stride - 1) / (2 * b.stride);
            b.count += added;
            if (axis == 0)
                p.extent.y = added;
            if (axis == 1)
                p.extent.x = added;
            if (axis == 2)
                p.extent.t = added;
        } else if (offset || axis != 3)
            return false;
        offset += p.extent.count();
        return true;
    }
};
struct Stencil {
    int near, far, kind, span;
    Stencil(unsigned w, unsigned i, unsigned end, unsigned pitch)
        : near(int(w * pitch)), far(int(min_u(w, end - i) * pitch)),
          kind(near != far                      ? 2
               : i >= 3 * w && i + 3 * w <= end ? 1
                                                : 0),
          span(int(w + min_u(w, end - i))) {}
    template <unsigned K> int eval(const i16 *p, unsigned width) const {
        int a = near;
        if constexpr (K == 2)
            return p[-a] + (p[far] - p[-a]) * int(width) / span;
        int sum = p[-a] + p[a];
        if constexpr (K == 1) {
            int v = 9 * sum - p[-3 * a] - p[3 * a];
            return (v + 7 + ((v >> 4) & 1)) >> 4;
        }
        (void)width;
        return (sum + ((sum >> 1) & 1)) >> 1;
    }
    int eval(const i16 *p, unsigned width) const {
        return kind == 1 ? eval<1>(p, width) : kind == 0 ? eval<0>(p, width) : eval<2>(p, width);
    }
};

// Encoder and decoder visit identical disjoint subsets in the same order.
// The callback owns the current position in the contiguous coefficient tape.
template <class Op> inline void visit(Shape d, const Plan &plan, const Pass &p, i16 *buf, Op &op) {
    auto &a = plan.a;
    Shape k = p.extent;
    unsigned ax = p.axis, step = p.step;
    for (unsigned j = 0; j < k.y; ++j) {
        unsigned y = (ax == 0 ? (2 * j + 1) * step : a[0].pos(j));
        for (unsigned i = 0; i < k.x; ++i) {
            unsigned x = (ax == 1 ? (2 * i + 1) * step : a[1].pos(i));
            unsigned off = (y * d.x + x) * d.t;
            auto row = buf + off;
            if (ax == 3) {
                for (unsigned h = 0; h < k.t; ++h)
                    op.point(row + a[2].pos(h), 0);
            } else if (ax == 2) {
                for (unsigned h = 0; h < k.t; ++h) {
                    unsigned t = (2 * h + 1) * step;
                    Stencil z(step, t, d.t - 1, 1);
                    op.point(row + t, z.eval(row + t, step));
                }
            } else {
                Stencil z(step, ax ? x : y, a[ax].end, ax ? d.t : d.x * d.t);
                if (k.t == d.t)
                    op.line(row, z, step, d.t);
                else
                    for (unsigned h = 0; h < k.t; ++h) {
                        auto dst = row + a[2].pos(h);
                        op.point(dst, z.eval(dst, step));
                    }
            }
        }
    }
}

struct Rebuild {
    const i16 *q;
    int gain;
    void point(i16 *dst, int pred) { *dst = i16(pred + gain * (*q++)); }
    template <unsigned K> void row(i16 *dst, const Stencil &z, unsigned width, unsigned n) {
        for (unsigned j = 0; j < n; ++j)
            dst[j] = i16(z.eval<K>(dst + j, width) + gain * q[j]);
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

inline void expand_float(Shape d, const i16 *buf, float bias, float unit, float *out, Strides str,
                         bool scaled) {
    for (unsigned j = 0; j < d.y; ++j)
        for (unsigned i = 0; i < d.x; ++i) {
            auto dst = out + j * str.y + i * str.x;
            for (unsigned h = 0; h < d.t; ++h)
                dst[h] = scaled ? (bias + float(buf[h])) / unit : bias + float(buf[h]) * unit;
            buf += d.t;
        }
}
} // namespace GF_NS
