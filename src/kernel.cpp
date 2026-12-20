#include "kernel.hpp"
#include "encode.hpp"

namespace {
using namespace GF_NS;
Bytes compress(const gf_options &o, const float *input) {
    const auto d = o.shape, t = o.tile;
    Layout l{};
    l.rank = o.rank;
    l.d = {d[0], d[1], d[2]};
    l.tile = {t[0], t[1], t[2]};
    l.eps = o.max_error;
    if (!l.setup())
        throw std::logic_error("unvalidated layout");
    return encode_file(l, input, int(o.level), max_u(1, o.threads));
}
gf_status decompress(const u8 *b, size_t bytes, float *output, size_t capacity, unsigned threads) {
    Index h;
    if (!h.parse(b, bytes) || bytes != h.bytes)
        return GF_INVALID;
    if (capacity < h.elements() || h.elements() > SIZE_MAX / 4)
        return GF_CAPACITY;
    std::unique_ptr<Model[]> tables(new Model[h.models]);
    if (!h.open(b, bytes, tables.get(), h.models))
        return GF_INVALID;
    std::atomic<bool> ok{true};
    // Assign all adjacent time slices of the same spatial block to one
    // worker when possible. This avoids cross-core writes to shared lines.
    unsigned group = (h.ny * h.nx >= threads * 4 ? h.nt : 1);
    const unsigned tasks = h.count / group;
    parallel(tasks, threads, [&](auto next) {
        std::unique_ptr<Scratch> s(new Scratch);
        for (unsigned job = next(); job < tasks && ok.load(std::memory_order_relaxed); job = next()) {
            unsigned end = (job + 1) * group;
            for (unsigned i = job * group; i < end; ++i) {
                if (!h.decode(i, b + h.offset(i), h.length(i), output + h.start(i), Strides::packed(h.d),
                              *s)) {
                    ok.store(false);
                    return;
                }
            }
        }
    });
    return ok ? GF_OK : GF_INVALID;
}
} // namespace
#if defined(GF_KERNEL_AVX2)
const Kernels avx2_kernels{compress, decompress};
#else
const Kernels portable_kernels{compress, decompress};
#endif
