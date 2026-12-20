// Optional experiment. Neither SPERR nor OpenMP is linked into GridFurl.
// Both codecs receive the same finite binary32 array. Each timed decoder
// allocates a fresh destination, which is validated and freed off the clock.
#include "cli_io.hpp"
#include "SPERR_C_API.h"
#include <random>
#include <numeric>

namespace {
using namespace cli_io;
using Clock = std::chrono::steady_clock;
using Memory = std::unique_ptr<void, decltype(&std::free)>;
struct Method {
    const char *name;
    float bound;
    gf_level level;
    bool sperr;
};
double elapsed(Clock::time_point start) {
    return 1000 * std::chrono::duration<double>(Clock::now() - start).count();
}
int bench(int argc, Char **argv) {
    require(argc >= 5 && argc <= 7,
            "compare_sperr INPUT.f32 YxXxT ERROR TIGHTER_ERROR [threads] [repeats]");
    gf_options cfg{};
    cfg.rank = shape(word(argv[2]), cfg.shape);
    require(cfg.rank == 3, "expected a volume");
    auto eps = error_limit(word(argv[3])), tight = error_limit(word(argv[4]));
    cfg.threads = argc >= 6 ? number(word(argv[5])) : 6;
    unsigned repeats = argc >= 7 ? number(word(argv[6])) : 5;
    require(tight > 0 && tight < eps && cfg.threads > 1 && cfg.threads <= 256 && repeats &&
                repeats <= 100,
            "check bounds, thread count and repeats");
    auto y = cfg.shape[0], x = cfg.shape[1], t = cfg.shape[2];
    size_t n = samples(cfg);
    Input file(argv[1]);
    auto a = floats(file, n);
    for (size_t i = 0; i < n; ++i)
        require(std::isfinite(a[i]), "supply a finite input for this comparison");
    const Method methods[] = {{"SPERR", eps, GF_BALANCED, true},
                              {"balanced", eps, GF_BALANCED, false},
                              {"balanced-tight", tight, GF_BALANCED, false},
                              {"compact-tight", tight, GF_COMPACT, false}};
    std::vector<unsigned> order(sizeof(methods) / sizeof(*methods));
    std::iota(order.begin(), order.end(), 0);
    std::mt19937 rng(20261220);
    std::puts(
        "round,method,bound,bytes,threads,encode_ms,decode_one_ms,decode_many_ms,max_abs,rmse,bias");
    // The warm-up (round zero) is kept in the CSV for inspection.
    for (unsigned round = 0; round <= repeats; ++round) {
        if (round)
            std::shuffle(order.begin(), order.end(), rng);
        for (auto k : order) {
            const auto &m = methods[k];
            cfg.level = m.level;
            cfg.max_error = m.bound;
            void *packed = nullptr;
            gf_buffer *buf = nullptr;
            size_t bytes = 0;
            auto start = Clock::now();
            if (m.sperr) {
                const int rc = C_API::sperr_comp_3d(a.get(), 1, t, x, y, 256, 256, 256, 3, eps,
                                                    cfg.threads, &packed, &bytes);
                require(!rc && packed && bytes, "SPERR encode failed");
            } else {
                check(gf_encode(a.get(), n, &cfg, &buf));
                bytes = gf_buffer_size(buf);
            }
            const double enc = elapsed(start);
            Memory own_packed(packed, std::free);
            Buffer own_buf(buf, gf_buffer_free);
            double times[2] = {};
            Metrics quality;
            for (unsigned pass = 0; pass < 2; ++pass) {
                unsigned many = pass ^ (round & 1);
                unsigned threads = many ? cfg.threads : 1;
                void *dst = nullptr;
                size_t dx = 0, dy = 0, dz = 0;
                start = Clock::now();
                if (m.sperr) {
                    const int rc =
                        C_API::sperr_decomp_3d(packed, bytes, 1, threads, &dx, &dy, &dz, &dst);
                    require(!rc && dst && dx == t && dy == x && dz == y, "SPERR decode failed");
                } else {
                    dst = std::malloc(n * sizeof(float));
                    require(dst, "allocation failed");
                    const auto status =
                        gf_decode(gf_buffer_data(buf), bytes, static_cast<float *>(dst), n, threads);
                    if (status != GF_OK) {
                        std::free(dst);
                        check(status);
                    }
                }
                times[many] = elapsed(start);
                Memory own_dst(dst, std::free);
                Metrics measured;
                measured.add(a.get(), static_cast<float *>(dst), n, m.bound);
                if (pass)
                    require(measured.peak == quality.peak && measured.sse == quality.sse &&
                                measured.bias == quality.bias,
                            "quality changed across thread counts");
                quality = measured;
            }
            std::printf("%u,%s,%.12g,%llu,%u,%.6f,%.6f,%.6f,%.15g,%.15g,%.15g\n", round, m.name,
                        double(m.bound), (unsigned long long)bytes, cfg.threads, enc, times[0], times[1],
                        quality.peak, std::sqrt(quality.sse / n), quality.bias / n);
            std::fflush(stdout);
        }
    }
    return 0;
}
} // namespace
#ifdef _WIN32
int wmain(int argc, cli_io::Char **argv)
#else
int main(int argc, cli_io::Char **argv)
#endif
    try {
    return bench(argc, argv);
} catch (const std::exception &e) {
    std::fprintf(stderr, "compare_sperr: %s\n", e.what());
    return 1;
}
