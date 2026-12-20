#include "gridfurl.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <vector>

#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        if (!(cond)) {                                                                                  \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);                             \
            std::abort();                                                                               \
        }                                                                                               \
    } while (0)
using Bytes = std::vector<uint8_t>;
using Field = std::vector<float>;
using U = uint32_t;
using Dims = std::array<U, 3>;
static std::mt19937 rng(4122026);
static unsigned cases = 0, extractions = 0;

static U read32(const uint8_t *p) {
    return U(p[0]) | (U(p[1]) << 8) | (U(p[2]) << 16) | (U(p[3]) << 24);
}
static void put32(uint8_t *p, U v) {
    for (int i = 0; i < 4; ++i)
        p[i] = uint8_t(v >> (8 * i));
}
static U crc(const uint8_t *b, size_t n) {
    U c = ~U(0);
    for (size_t i = 0; i < n; ++i) {
        c ^= b[i];
        for (unsigned j = 0; j < 8; ++j)
            c = (c >> 1) ^ ((c & 1) ? 0x82f63b78u : 0);
    }
    return ~c;
}
static void set_word(float &f, U v) {
    std::memcpy(&f, &v, 4);
}
static gf_options options(Dims shape, Dims tile, float eps, U level) {
    gf_options o{};
    o.rank = shape[0] != 1 ? 3 : shape[1] != 1 ? 2 : 1;
    std::copy(shape.begin(), shape.end(), o.shape);
    std::copy(tile.begin(), tile.end(), o.tile);
    o.max_error = eps;
    o.level = level;
    o.threads = 1;
    return o;
}
static Bytes encode(const Field &src, const gf_options &o) {
    gf_buffer *b = nullptr;
    CHECK(gf_encode(src.data(), src.size(), &o, &b) == GF_OK && b);
    Bytes file(gf_buffer_data(b), gf_buffer_data(b) + gf_buffer_size(b));
    gf_buffer_free(b);
    return file;
}
static void check_values(const Field &src, const Field &decoded, float eps) {
    CHECK(src.size() == decoded.size());
    for (size_t i = 0; i < src.size(); ++i) {
        if (!eps || !std::isfinite(src[i]))
            CHECK(!std::memcmp(&src[i], &decoded[i], 4));
        else
            CHECK(std::abs(double(src[i]) - decoded[i]) <= double(eps));
    }
}
static void check_tiles(const Bytes &file, const gf_info &meta, const Field &all) {
    Bytes prefix(file.begin(), file.begin() + meta.index_bytes);
    gf_reader *reader = nullptr;
    CHECK(gf_open(prefix.data(), prefix.size(), &reader) == GF_OK && reader);
    std::fill(prefix.begin(), prefix.end(), uint8_t(255)); // The reader owns an independent copy.
    gf_tile_info tile{};
    CHECK(gf_locate(reader, meta.tiles, &tile) == GF_ARGUMENT);
    uint64_t offset = meta.index_bytes;
    size_t count = 0;
    for (U i = 0; i < meta.tiles; ++i) {
        CHECK(gf_locate(reader, i, &tile) == GF_OK);
        CHECK(tile.offset == offset && tile.offset + tile.bytes <= file.size());
        offset += tile.bytes;
        count += tile.values;
        Field out(tile.values);
        auto p = tile.bytes ? file.data() + tile.offset : nullptr;
        CHECK(gf_decode_tile(reader, i, p, tile.bytes, out.data(), out.size()) == GF_OK);
        CHECK(gf_decode_tile(reader, i, p, tile.bytes, out.data(), out.size() - 1) == GF_CAPACITY);
        if (tile.bytes) {
            CHECK(gf_decode_tile(reader, i, p, tile.bytes - 1, out.data(), out.size()) == GF_INVALID);
            Bytes copy(p, p + tile.bytes);
            copy[rng() % tile.bytes] ^= 4;
            CHECK(gf_decode_tile(reader, i, copy.data(), copy.size(), out.data(), out.size()) ==
                  GF_INVALID);
        }
        for (int j = 0; j < 3; ++j)
            CHECK(tile.shape[j] && tile.shape[j] + tile.origin[j] <= meta.shape[j]);
        for (U y = 0; y < tile.shape[0]; ++y)
            for (U x = 0; x < tile.shape[1]; ++x) {
                size_t from =
                    ((size_t(y) + tile.origin[0]) * meta.shape[1] + x + tile.origin[1]) * meta.shape[2] +
                    tile.origin[2];
                size_t to = (size_t(y) * tile.shape[1] + x) * tile.shape[2];
                CHECK(!std::memcmp(out.data() + to, all.data() + from, tile.shape[2] * 4));
            }
        ++extractions;
    }
    CHECK(count == all.size() && offset == file.size());
    gf_close(reader);
}
static void trial(const Field &src, gf_options o, bool threaded = false) {
    auto file = encode(src, o);
    gf_info meta{};
    CHECK(gf_get_info(file.data(), GF_HEADER_SIZE, &meta) == GF_OK);
    CHECK(meta.values == src.size() && meta.file_bytes == file.size() && meta.rank == o.rank);
    CHECK(meta.max_error == o.max_error && std::equal(o.shape, o.shape + 3, meta.shape));
    CHECK(meta.file_bytes <= src.size() * 4 + 64 + 8 * ((meta.tiles + 255) / 256) + 9 * meta.tiles);
    Field out(src.size());
    CHECK(gf_decode(file.data(), file.size(), out.data(), out.size(), threaded ? 3 : 1) == GF_OK);
    check_values(src, out, o.max_error);
    check_tiles(file, meta, out);
    if (threaded) {
        o.threads = 3;
        CHECK(file == encode(src, o));
        Field other(src.size());
        CHECK(gf_decode(file.data(), file.size(), other.data(), other.size(), 1) == GF_OK);
        CHECK(!std::memcmp(out.data(), other.data(), out.size() * 4));
    }
    CHECK(gf_decode(file.data(), file.size() - 1, out.data(), out.size(), 1) == GF_INVALID);
    CHECK(gf_decode(file.data(), file.size(), out.data(), out.size() - 1, 1) == GF_CAPACITY);
    gf_reader *reader = nullptr;
    CHECK(gf_open(file.data(), meta.index_bytes - 1, &reader) == GF_INVALID && !reader);
    for (size_t p : {size_t(4), size_t(38), size_t(60), size_t(64), file.size() - 1}) {
        file[p] ^= 32;
        CHECK(gf_decode(file.data(), file.size(), out.data(), out.size(), 1) != GF_OK);
        file[p] ^= 32;
    }
    ++cases;
}

static Field generate(Dims d, unsigned kind) {
    Field f(static_cast<size_t>(d[0]) * d[1] * d[2]);
    for (U y = 0; y < d[0]; ++y)
        for (U x = 0; x < d[1]; ++x)
            for (U t = 0; t < d[2]; ++t) {
                size_t i = (size_t(y) * d[1] + x) * d[2] + t;
                switch (kind) {
                case 0:
                    f[i] = float(20 * std::sin(0.051 * x + 0.007 * t) + y * .03 + std::cos(0.11 * t));
                    break;
                case 1:
                    f[i] = float(int((rng() >> 7) % 3000) - 1200) / 32;
                    break;
                case 2:
                    set_word(f[i], rng());
                    break;
                case 3:
                    f[i] = 0.f;
                    break;
                case 4:
                    set_word(f[i], 0x7fa04e21);
                    break;
                case 5:
                    f[i] = float(1.0e18 + std::sin(.02 * i) * 1e14);
                    break;
                case 6:
                    f[i] = std::sin(.1f * float(i));
                    if (i % 53 == 0)
                        set_word(f[i], 0x7fc00000u + U(i));
                    break;
                default:
                    f[i] = i % 118 < 32 ? 0.f : float(std::sin(.03 * i) * .0006);
                    break;
                }
            }
    return f;
}
static void bad_arguments() {
    auto o = options({1, 1, 1}, {0, 0, 0}, 0, GF_FAST);
    float v = 0;
    gf_buffer *buf = nullptr;
    CHECK(gf_encode(nullptr, 1, &o, &buf) == GF_ARGUMENT);
    CHECK(gf_encode(&v, 0, &o, &buf) == GF_ARGUMENT && !buf);
    o.rank = 0;
    CHECK(gf_encode(&v, 1, &o, &buf) == GF_ARGUMENT);
    o.rank = 1;
    o.tile[0] = 1;
    CHECK(gf_encode(&v, 1, &o, &buf) == GF_ARGUMENT);
    o.tile[0] = 0;
    o.max_error = -1;
    CHECK(gf_encode(&v, 1, &o, &buf) == GF_ARGUMENT);
    o.max_error = std::numeric_limits<float>::infinity();
    CHECK(gf_encode(&v, 1, &o, &buf) == GF_ARGUMENT);
    o.max_error = std::numeric_limits<float>::quiet_NaN();
    CHECK(gf_encode(&v, 1, &o, &buf) == GF_ARGUMENT);
    o.max_error = 0;
    o.level = 3;
    CHECK(gf_encode(&v, 1, &o, &buf) == GF_ARGUMENT);
    o.level = 0;
    o.threads = 257;
    CHECK(gf_encode(&v, 1, &o, &buf) == GF_ARGUMENT);
    o.threads = 1;
    o.tile[0] = o.tile[1] = o.tile[2] = 256;
    CHECK(gf_encode(&v, 1, &o, &buf) == GF_ARGUMENT);
    o = options({0, 4, 9}, {0, 0, 0}, 0, GF_FAST);
    CHECK(gf_encode(&v, 1, &o, &buf) == GF_ARGUMENT);
    o = options({1, 1, 1}, {2, 2, 2}, 0, GF_FAST);
    CHECK(gf_encode(&v, 1, &o, &buf) == GF_ARGUMENT);
    CHECK(!gf_buffer_data(nullptr) && !gf_buffer_size(nullptr));
    gf_close(nullptr);
    gf_buffer_free(nullptr);
}
static void checked_mutations() {
    // Exercise the parser beyond the checksums with bounded, recomputed fixtures.
    Dims d{7, 13, 31};
    auto src = generate(d, 0);
    auto file = encode(src, options(d, d, .05f, GF_BALANCED));
    U index = read32(file.data() + 36);
    CHECK(file.at(index) == 2);
    Field out(src.size());
    for (unsigned j = 0; j < 2000; ++j) {
        auto a = file;
        U pos = j < 500 ? 80 + rng() % (index - 80) : index + rng() % (U(file.size()) - index);
        a.at(pos) ^= uint8_t(1u << (rng() % 8));
        put32(a.data() + 76, crc(a.data() + index, a.size() - index));
        put32(a.data() + 56, crc(a.data() + 64, index - 64));
        put32(a.data() + 60, crc(a.data(), 60));
        auto rc = gf_decode(a.data(), a.size(), out.data(), out.size(), 1);
        CHECK(rc == GF_OK || rc == GF_INVALID);
    }
    for (U j = 0; j < 32; ++j) {
        auto a = file;
        a.at(index + 9) = uint8_t(j); // a valid plan begins with the corner band
        put32(a.data() + 76, crc(a.data() + index, a.size() - index));
        put32(a.data() + 56, crc(a.data() + 64, index - 64));
        put32(a.data() + 60, crc(a.data(), 60));
        CHECK(gf_decode(a.data(), a.size(), out.data(), out.size(), 1) == GF_INVALID);
    }
}

int main() {
    bad_arguments();
    for (U level = 0; level < 3; ++level) {
        for (Dims d : {Dims{1, 1, 1}, Dims{1, 1, 3179}, Dims{1, 256, 256}, Dims{17, 33, 112},
                       Dims{32, 32, 64}, Dims{31, 49, 121}, Dims{21, 17, 1}, Dims{2, 2, 256}}) {
            auto f = generate(d, 0);
            trial(f, options(d, {0, 0, 0}, .125f, level), true);
        }
        Dims d = {16, 16, 256};
        for (unsigned k = 0; k < 8; ++k) {
            auto f = generate(d, k);
            trial(f, options(d, d, k == 5 ? 1e11f : .00005f, level));
            trial(f, options(d, d, 0, level));
        }
    }
    Dims d{17, 13, 33};
    auto f = generate(d, 6);
    for (unsigned i = 0; i < 5; ++i)
        set_word(f[i], std::array<U, 5>{0x80000000, 0x7fc00341, 0x7f800000, 0xff800000, 1}[i]);
    trial(f, options(d, {3, 3, 3}, 0, 1), true);
    trial(f, options(d, d, .125f, 1));
    for (unsigned i = 0; i < 100; ++i) {
        Dims p{U(1 + rng() % 30), U(1 + rng() % 21), U(1 + rng() % 53)};
        Dims t{U(3 + rng() % 31), U(4 + rng() % 25), U(5 + rng() % 61)};
        if (p[0] == 1) {
            t[0] = 1;
            if (p[1] == 1)
                t[1] = 1;
        }
        float eps = std::array<float, 7>{.1f, 0.f, 1.e-5f, 4.f, 1.e-42f, .0001f, 1.e30f}[i % 7];
        trial(generate(p, i % 8), options(p, t, eps, i % 3));
    }
    // Sparse curves, long runs and isolated exceptions share one patch stream.
    for (U t : {1u, 9u, 127u, 256u}) {
        Dims shape = {8, 32, t};
        auto a = generate(shape, 0);
        for (U i = 0; i < a.size(); ++i) {
            U r = i / t;
            if (r % 7 == 0 || r > 212)
                set_word(a[i], 0x7fa00442);
            else if (r % 5 == 0)
                a[i] = i % 2 ? .01f : -.01f;
            else if ((i + 1) % 751 == 0)
                set_word(a[i], 0xff800000);
        }
        trial(a, options(shape, shape, .1f, GF_BALANCED), true);
        trial(a, options(shape, shape, .1f, GF_COMPACT));
    }
    Dims edge = {1, 256, 256};
    Field g(65536, 0);
    set_word(g[0], 0x7fc00008);
    set_word(g[65535], 0x7f800000);
    trial(g, options(edge, edge, .25f, GF_BALANCED));
    trial(g, options(edge, edge, 0, GF_FAST));
    // Decimal division, integer centering, negative zero, NaNs and the
    // largest possible difference between two int16 coefficients.
    Dims decimal = {17, 33, 112};
    Field measured(17 * 33 * 112);
    for (unsigned scale : {1u, 20u, 100u, 10000u}) {
        for (unsigned i = 0; i < measured.size(); ++i)
            measured[i] = float(91000 + int(i % 997) - 500) / float(scale);
        trial(measured, options(decimal, decimal, 0, GF_BALANCED), true);
        set_word(measured[16], 0x80000000);
        set_word(measured[209], 0x7f800000);
        set_word(measured[3], 0xffc78901);
        trial(measured, options(decimal, decimal, 0, GF_COMPACT));
    }
    for (unsigned i = 0; i < measured.size(); ++i)
        measured[i] = float(i % 2 ? -32768 : 32767);
    trial(measured, options(decimal, decimal, 0, GF_FAST));
    checked_mutations();
    std::printf("Verified %u arrays, %u independent tiles and 2032 checksum-aware mutations.\n", cases,
                extractions);
}
