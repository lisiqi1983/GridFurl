#pragma once
#ifndef _WIN32
#define _FILE_OFFSET_BITS 64
#endif
#include "gridfurl.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace cli_io {
using std::string;
using Byte = uint8_t;
#ifdef _WIN32
using Char = wchar_t;
#define PATH_TEXT(s) L##s
inline FILE *open_file(const Char *p, const Char *m) {
    return _wfopen(p, m);
}
inline auto seek_file = _fseeki64;
inline auto tell_file = _ftelli64;
#else
using Char = char;
#define PATH_TEXT(s) s
inline FILE *open_file(const Char *p, const Char *m) {
    return std::fopen(p, m);
}
inline auto seek_file = fseeko;
inline auto tell_file = ftello;
#endif
using File = std::unique_ptr<FILE, int (*)(FILE *)>;
using Buffer = std::unique_ptr<gf_buffer, decltype(&gf_buffer_free)>;
using Reader = std::unique_ptr<gf_reader, decltype(&gf_close)>;

inline void require(bool condition, const char *msg) {
    if (!condition)
        throw std::runtime_error(msg);
}
inline void check(gf_status status) {
    if (status != GF_OK)
        throw std::runtime_error(gf_message(status));
}
inline string word(const Char *p) {
    string s;
    for (; *p; ++p) {
        require(unsigned(*p) < 128, "expected an ASCII command, option or number");
        s.push_back(char(*p));
    }
    return s;
}
inline uint32_t number(const string &s) {
    uint32_t n = 0;
    auto result = std::from_chars(s.data(), s.data() + s.size(), n);
    require(result.ec == std::errc() && result.ptr == s.data() + s.size(), "invalid unsigned integer");
    return n;
}
inline unsigned shape(const string &s, uint32_t *out) {
    uint32_t d[3] = {1, 1, 1};
    size_t pos = 0;
    unsigned rank = 0;
    for (;;) {
        require(rank < 3, "at most three dimensions");
        size_t sep = s.find_first_of("xX,", pos);
        uint32_t n = number(s.substr(pos, sep - pos));
        require(n > 0, "dimensions must be positive");
        d[0] = d[1];
        d[1] = d[2];
        d[2] = n;
        ++rank;
        if (sep == string::npos)
            break;
        pos = sep + 1;
    }
    std::copy(d, d + 3, out);
    return rank;
}
inline float error_limit(const string &s) {
    char *p = nullptr;
    errno = 0;
    double requested = std::strtod(s.c_str(), &p);
    require(errno != ERANGE && !s.empty() && p == s.c_str() + s.size() && std::isfinite(requested) &&
                requested >= 0 && requested <= std::numeric_limits<float>::max(),
            "invalid maximum error");
    float f = float(requested);
    if (f > requested)
        f = std::nextafter(f, 0.f);
    require(f > 0 || requested == 0, "maximum error too small");
    return f;
}
struct Input {
    File f;
    uint64_t length;
    explicit Input(const Char *path) : f(open_file(path, PATH_TEXT("rb")), std::fclose) {
        require(f && !seek_file(f.get(), 0, SEEK_END), "cannot open or seek input");
        auto end = tell_file(f.get());
        require(end > 0 && !seek_file(f.get(), 0, SEEK_SET), "empty or unreadable input");
        length = uint64_t(end);
    }
    void read(void *p, size_t n) { require(!n || std::fread(p, 1, n, f.get()) == n, "short read"); }
    gf_info header() {
        Byte h[GF_HEADER_SIZE];
        read(h, sizeof h);
        gf_info meta{};
        check(gf_get_info(h, sizeof h, &meta));
        require(meta.file_bytes == length, "archive length mismatch");
        require(!seek_file(f.get(), 0, SEEK_SET), "cannot rewind input");
        return meta;
    }
};
inline void save(const Char *path, const void *data, size_t bytes) {
    auto f = open_file(path, PATH_TEXT("wbx"));
    require(f != nullptr, "destination exists or cannot be created");
    bool complete = std::fwrite(data, 1, bytes, f) == bytes;
    bool closed = std::fclose(f) == 0;
    if (!complete || !closed) {
#ifdef _WIN32
        _wremove(path);
#else
        std::remove(path);
#endif
        throw std::runtime_error("cannot write output");
    }
}
inline size_t samples(const gf_options &p) {
    size_t n = 1;
    for (auto d : p.shape) {
        require(d && n <= SIZE_MAX / 4 / d, "shape is too large");
        n *= d;
    }
    return n;
}
inline std::unique_ptr<float[]> floats(Input &file, size_t count) {
    require(count <= SIZE_MAX / 4 && file.length == 4 * count, "input does not match Float32 shape");
    std::unique_ptr<float[]> out(new float[count]);
    file.read(out.get(), count * 4);
    return out;
}
struct Metrics {
    uint64_t n = 0, special = 0;
    double peak = 0, sse = 0, bias = 0;
    void add(const float *source, const float *result, size_t count, float limit) {
        for (size_t i = 0; i < count; ++i) {
            if (limit == 0 || !std::isfinite(source[i])) {
                require(!std::memcmp(source + i, result + i, 4), "exact value mismatch");
                if (!std::isfinite(source[i])) {
                    ++special;
                    continue;
                }
            }
            double error = double(result[i]) - source[i];
            require(std::abs(error) <= limit, "absolute error bound exceeded");
            peak = std::max(peak, std::abs(error));
            sse += error * error;
            bias += error;
            ++n;
        }
    }
    void report() const {
        std::printf("{\"verified\":true,\"finite\":%llu,\"special\":%llu,\"max_abs\":%.14g,"
                    "\"rmse\":%.14g,\"bias\":%.14g}\n",
                    (unsigned long long)n, (unsigned long long)special, peak,
                    n ? std::sqrt(sse / n) : 0., n ? bias / n : 0.);
    }
};

inline gf_options parse_options(int argc, Char **argv) {
    require(!(argc % 2), "expected option-value pairs");
    gf_options p{};
    p.level = GF_BALANCED;
    unsigned tile_rank = 0;
    bool has_error = false;
    for (int i = 0; i < argc; i += 2) {
        auto key = word(argv[i]), v = word(argv[i + 1]);
        if (key == "--shape")
            p.rank = shape(v, p.shape);
        else if (key == "--tile")
            tile_rank = shape(v, p.tile);
        else if (key == "--threads")
            p.threads = number(v);
        else if (key == "--error") {
            p.max_error = error_limit(v);
            has_error = true;
        } else if (key == "--level") {
            require(v == "compact" || v == "balanced" || v == "fast", "unknown level");
            p.level = v == "fast" ? GF_FAST : v == "compact" ? GF_COMPACT : GF_BALANCED;
        } else
            throw std::runtime_error("unknown option");
    }
    require(p.rank && has_error && (!tile_rank || tile_rank == p.rank),
            "missing shape/error or mismatched tile rank");

    return p;
}
} // namespace cli_io
