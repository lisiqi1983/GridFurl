// A reproducible public-API benchmark. I/O, reference comparisons and
// output allocation are outside the timed decode. Index validation,
// checksums, table construction and thread creation are included.
#include "cli_io.hpp"

namespace {
using namespace cli_io;
using Clock = std::chrono::steady_clock;
using Times = std::vector<double>;
double elapsed(Clock::time_point t) {
    return std::chrono::duration<double>(Clock::now() - t).count();
}
double median(Times seconds) {
    std::sort(seconds.begin(), seconds.end());
    return (seconds[seconds.size() / 2] + seconds[(seconds.size() - 1) / 2]) * .5;
}
void print_times(const char *key, const Times &v, double bytes) {
    std::printf(",\"%s\":{\"seconds\":[", key);
    for (size_t i = 0; i < v.size(); ++i)
        std::printf("%s%.9f", i ? "," : "", v[i]);
    double sec = median(v);
    std::printf("],\"median_s\":%.9f,\"GB_s\":%.6f}", sec, sec ? bytes * 1e-9 / sec : 0);
}

struct Config {
    unsigned enc = 3, dec = 5;
    const Char *archive = nullptr;
    gf_options opt;
    Config(int argc, Char **argv) {
        std::vector<Char *> options;
        require(argc >= 6 && !(argc % 2), "expected a raw file, --shape and --error");
        for (int i = 2; i < argc; i += 2) {
            auto key = word(argv[i]);
            if (key == "--enc")
                enc = number(word(argv[i + 1]));
            else if (key == "--dec")
                dec = number(word(argv[i + 1]));
            else if (key == "--save")
                archive = argv[i + 1];
            else {
                options.push_back(argv[i]);
                options.push_back(argv[i + 1]);
            }
        }
        require(enc > 0 && dec > 0 && enc <= 100 && dec <= 100, "repeat counts must be in 1..100");
        opt = parse_options(int(options.size()), options.data());
        if (!opt.threads)
            opt.threads = 1;
    }
};
struct RandomRead {
    double setup_us, p50_us, p95_us, mean_bytes;
};
RandomRead sample_tiles(const Byte *file, const gf_info &meta) {
    gf_reader *ptr = nullptr;
    auto begin = Clock::now();
    check(gf_open(file, meta.index_bytes, &ptr));
    double setup = elapsed(begin);
    Reader reader(ptr, gf_close);
    std::vector<float> dst(65536);
    Times samples;
    double bytes = 0;
    unsigned state = 7921453;
    constexpr unsigned count = 512;
    for (unsigned i = 0; i < count + 1; ++i) {
        state = 1664525u * state + 1013904223u;
        auto id = unsigned((uint64_t(state) * meta.tiles) >> 32);
        gf_tile_info tile{};
        auto start = Clock::now();
        check(gf_locate(ptr, id, &tile));
        check(gf_decode_tile(ptr, id, file + tile.offset, tile.bytes, dst.data(), dst.size()));
        double sec = elapsed(start);
        if (i) {
            samples.push_back(sec);
            bytes += tile.bytes;
        }
    }
    std::sort(samples.begin(), samples.end());
    return {setup * 1e6, median(samples) * 1e6, samples[(95 * count - 1) / 100] * 1e6, bytes / count};
}
int bench(int argc, Char **argv) {
    if (argc == 1 || word(argv[1]) == "--help") {
        std::puts("gridfurl_bench INPUT.f32 --shape YxXxT --error ABS [--level fast|balanced|compact]\n"
                  "    [--threads N] [--tile YxXxT] [--enc 3] [--dec 5] [--save OUTPUT.gfz]\n"
                  "One warm-up per operation, then median times. Values are checked against the input.");
        return argc == 1 ? 1 : 0;
    }
    Config cfg(argc, argv);
    auto &p = cfg.opt;
    size_t n = samples(p);
    Input input(argv[1]);
    auto raw = floats(input, n);
    Buffer archive(nullptr, gf_buffer_free);
    Times encode, one, many;
    for (unsigned j = 0; j <= cfg.enc; ++j) {
        gf_buffer *buf = nullptr;
        auto start = Clock::now();
        check(gf_encode(raw.get(), n, &p, &buf));
        double sec = elapsed(start);
        Buffer trial(buf, gf_buffer_free);
        if (j) {
            encode.push_back(sec);
            require(gf_buffer_size(buf) == gf_buffer_size(archive.get()) &&
                        std::memcmp(gf_buffer_data(buf), gf_buffer_data(archive.get()),
                                    gf_buffer_size(buf)) == 0,
                    "encoded bytes changed between runs");
        } else
            archive = std::move(trial);
    }
    auto data = gf_buffer_data(archive.get());
    auto bytes = gf_buffer_size(archive.get());
    gf_info m{};
    check(gf_get_info(data, bytes, &m));
    require(m.values == n && m.file_bytes == bytes, "invalid output size");
    auto dst = std::make_unique<float[]>(n);
    auto decode = [&](unsigned workers, Times &out, bool record) {
        auto start = Clock::now();
        check(gf_decode(data, bytes, dst.get(), n, workers));
        double sec = elapsed(start);
        if (record)
            out.push_back(sec);
    };
    for (unsigned j = 0; j <= cfg.dec; ++j) {
        if (p.threads != 1 && j % 2)
            decode(p.threads, many, j != 0);
        decode(1, one, j != 0);
        if (p.threads != 1 && j % 2 == 0)
            decode(p.threads, many, j != 0);
    }
    Metrics err;
    err.add(raw.get(), dst.get(), n, p.max_error);
    auto query = sample_tiles(data, m);
    if (cfg.archive)
        save(cfg.archive, data, bytes);
    double size = double(n) * 4;
    const char *levels[] = {"fast", "balanced", "compact"};
    std::printf("{\"level\":\"%s\",\"threads\":%u,\"rank\":%u,\"shape\":[%u,%u,%u],"
                "\"tile\":[%u,%u,%u],\"max_error\":%.12g,\"values\":%llu,\"tiles\":%u,"
                "\"bytes\":%llu,\"index\":%u,\"ratio\":%.6f,\"bits_per_value\":%.6f,"
                "\"verified\":true,\"special\":%llu,\"max_abs\":%.14g,\"rmse\":%.14g,\"bias\":%.14g",
                levels[p.level], p.threads, m.rank, m.shape[0], m.shape[1], m.shape[2], m.tile[0],
                m.tile[1], m.tile[2], double(m.max_error), (unsigned long long)n, m.tiles,
                (unsigned long long)bytes, m.index_bytes, size / bytes, 32. * bytes / size,
                (unsigned long long)err.special, err.peak, err.n ? std::sqrt(err.sse / err.n) : 0.,
                err.n ? err.bias / err.n : 0.);
    print_times("encode", encode, size);
    print_times("decode_one", one, size);
    if (!many.empty())
        print_times("decode_parallel", many, size);
    std::printf(",\"random_tile\":{\"index_us\":%.3f,\"p50_us\":%.3f,"
                "\"p95_us\":%.3f,\"mean_bytes\":%.1f}}\n",
                query.setup_us, query.p50_us, query.p95_us, query.mean_bytes);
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
    std::fprintf(stderr, "gridfurl_bench: %s\n", e.what());
    return 1;
}
