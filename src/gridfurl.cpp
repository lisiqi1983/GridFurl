#include "gridfurl.h"
#include "kernel.hpp"
#include "file.hpp"
#include <memory>
#include <limits>
#include <new>
#include <cfenv>
#include <cstring>

using namespace gf;
using Bytes = std::vector<u8>;
struct gf_buffer {
    Bytes data;
};
struct gf_reader {
    Index view;
    Bytes bytes;
    std::unique_ptr<Model[]> models;
};
namespace {
const Kernels &kernels() {
#if defined(GF_DISPATCH_X86)
    static const bool accelerated = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("bmi2") &&
                                    __builtin_cpu_supports("bmi") && __builtin_cpu_supports("sse4.2") &&
                                    __builtin_cpu_supports("popcnt");
    if (accelerated)
        return avx2_kernels;
#endif
    return portable_kernels;
}
constexpr bool little_endian() {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
    return false;
#else
    return true;
#endif
}
bool compatible() {
    return little_endian() && std::numeric_limits<float>::is_iec559 && std::fegetround() == FE_TONEAREST;
}
void store_shape(uint32_t *p, Shape d) {
    p[0] = d.y;
    p[1] = d.x;
    p[2] = d.t;
}
Shape load_shape(const uint32_t *p) {
    return {p[0], p[1], p[2]};
}
Shape auto_tile(Shape d) {
    if (d.y == 1)
        return {1, min_u(d.x, 256), min_u(d.t, 256)};
    if (d.t == 1)
        return {min_u(d.y, 256), min_u(d.x, 256), 1};
    // Prefer long contiguous traces but keep spatial endpoints on
    // dyadic knots. Split only when the full trace would exceed the cap.
    unsigned y = min_u(d.t > 60 ? 17 : 33, d.y), x = min_u(33, d.x);
    return {y, x, min_u(d.t, min_u(112, MAX_N / (y * x)))};
}
template <typename F> gf_status safely(F f) noexcept {
    try {
        return f();
    } catch (const std::bad_alloc &) {
        return GF_MEMORY;
    } catch (...) {
        return GF_INTERNAL;
    }
}
} // namespace

extern "C" {
const char *gf_message(gf_status status) {
    switch (status) {
    case GF_OK:
        return "success";
    case GF_ARGUMENT:
        return "invalid argument or dimensions";
    case GF_INVALID:
        return "invalid, truncated or corrupted GridFurl file";
    case GF_CAPACITY:
        return "output buffer too small";
    case GF_MEMORY:
        return "allocation failed";
    case GF_UNSUPPORTED:
        return "requires little-endian IEEE binary32 with round-to-nearest";
    default:
        return "internal error";
    }
}

gf_status gf_encode(const float *input, size_t count, const gf_options *options, gf_buffer **out) {
    if (!out)
        return GF_ARGUMENT;
    *out = nullptr;
    if (!input || !options || options->threads > 256 || options->level > GF_COMPACT)
        return GF_ARGUMENT;
    if (!compatible())
        return GF_UNSUPPORTED;
    Layout l{};
    l.rank = options->rank;
    l.d = load_shape(options->shape);
    l.tile = load_shape(options->tile);
    l.eps = options->max_error;
    if (!l.d.y || !l.d.x || !l.d.t)
        return GF_ARGUMENT;
    if (!l.tile.y && !l.tile.x && !l.tile.t)
        l.tile = auto_tile(l.d);
    if (!l.setup() || count != l.elements() || count > SIZE_MAX / 4)
        return GF_ARGUMENT;
    return safely([&]() {
        auto result = std::make_unique<gf_buffer>();
        gf_options cfg = *options;
        store_shape(cfg.tile, l.tile);
        result->data = kernels().encode(cfg, input);
        *out = result.release();
        return GF_OK;
    });
}
const uint8_t *gf_buffer_data(const gf_buffer *p) {
    return p ? p->data.data() : nullptr;
}
size_t gf_buffer_size(const gf_buffer *p) {
    return p ? p->data.size() : 0;
}
void gf_buffer_free(gf_buffer *p) {
    delete p;
}

gf_status gf_get_info(const void *data, size_t bytes, gf_info *info) {
    if (!data || !info)
        return GF_ARGUMENT;
    Header h;
    if (!h.parse(static_cast<const u8 *>(data), bytes))
        return GF_INVALID;
    info->rank = h.rank;
    store_shape(info->shape, h.d);
    store_shape(info->tile, h.tile);
    info->max_error = h.eps;
    info->tiles = h.count;
    info->index_bytes = h.size;
    info->file_bytes = h.bytes;
    info->values = h.elements();
    return GF_OK;
}
gf_status gf_decode(const void *data, size_t bytes, float *output, size_t capacity, uint32_t threads) {
    if (!data || !output || threads > 256)
        return GF_ARGUMENT;
    if (!compatible())
        return GF_UNSUPPORTED;
    const auto b = static_cast<const u8 *>(data);
    return safely([&]() { return kernels().decode(b, bytes, output, capacity, max_u(1, threads)); });
}
gf_status gf_open(const void *data, size_t bytes, gf_reader **out) {
    if (!out)
        return GF_ARGUMENT;
    *out = nullptr;
    if (!data)
        return GF_ARGUMENT;
    if (!compatible())
        return GF_UNSUPPORTED;
    const auto b = static_cast<const u8 *>(data);
    return safely([&]() {
        auto reader = std::make_unique<gf_reader>();
        Index &h = reader->view;
        if (!h.parse(b, bytes) || h.size > bytes)
            return GF_INVALID;
        reader->bytes.assign(b, b + h.size);
        reader->models.reset(new Model[h.models]);
        if (!h.open(reader->bytes.data(), h.size, reader->models.get(), h.models))
            return GF_INVALID;
        *out = reader.release();
        return GF_OK;
    });
}
gf_status gf_locate(const gf_reader *reader, uint32_t id, gf_tile_info *tile) {
    if (!reader || !tile || id >= reader->view.count)
        return GF_ARGUMENT;
    const Index &h = reader->view;
    Shape k = h.shape(id);
    store_shape(tile->origin, h.origin(id));
    store_shape(tile->shape, k);
    tile->offset = h.offset(id);
    tile->bytes = h.length(id);
    tile->values = k.count();
    return GF_OK;
}
gf_status gf_decode_tile(const gf_reader *reader, uint32_t id, const void *payload, size_t bytes,
                         float *output, size_t capacity) {
    if (!reader || !output || (!payload && bytes) || id >= reader->view.count)
        return GF_ARGUMENT;
    if (!compatible())
        return GF_UNSUPPORTED;
    auto &h = reader->view;
    auto d = h.shape(id);
    if (capacity < d.count())
        return GF_CAPACITY;
    return safely([&]() {
        std::unique_ptr<Scratch> s(new Scratch);
        return h.decode(id, static_cast<const u8 *>(payload), bytes, output, Strides::packed(d), *s)
                   ? GF_OK
                   : GF_INVALID;
    });
}
void gf_close(gf_reader *reader) {
    delete reader;
}
} // extern "C"
