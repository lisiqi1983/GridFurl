#include "cli_io.hpp"

namespace {
using namespace cli_io;
void print_shape(const uint32_t *d, unsigned rank) {
    std::putchar('[');
    for (unsigned i = 3 - rank; i < 3; ++i)
        std::printf("%s%u", i == 3 - rank ? "" : ",", d[i]);
    std::putchar(']');
}
void info(const gf_info &meta) {
    std::printf("{\"format\":\"GridFurl\",\"version\":%u,\"dtype\":\"float32\",\"shape\":",
                GF_FORMAT_VERSION);
    print_shape(meta.shape, meta.rank);
    std::printf(",\"tile\":");
    print_shape(meta.tile, meta.rank);
    std::printf(",\"max_error\":%.12g,\"tiles\":%u,\"values\":%llu,\"index_bytes\":%u,"
                "\"file_bytes\":%llu,\"bits_per_value\":%.6f}\n",
                double(meta.max_error), meta.tiles, (unsigned long long)meta.values, meta.index_bytes,
                (unsigned long long)meta.file_bytes, 8. * double(meta.file_bytes) / double(meta.values));
}
void usage() {
    std::puts("GridFurl | tiled Float32 compression\n"
              "  gridfurl pack INPUT.f32 OUTPUT.gfz --shape YxXxT --error ABS\n"
              "                 [--level fast|balanced|compact] [--tile YxXxT] [--threads N]\n"
              "  gridfurl info INPUT.gfz\n"
              "  gridfurl unpack INPUT.gfz OUTPUT.f32 [--threads N]\n"
              "  gridfurl verify INPUT.gfz REFERENCE.f32 [--threads N]\n"
              "  gridfurl tile INPUT.gfz TILE_ID OUTPUT.f32\n"
              "Input is a 1-D, 2-D or 3-D C-order array of little-endian binary32 values.\n"
              "Absolute error zero preserves every bit. Output files must be new.");
}
void pack(int argc, Char **argv) {
    require(argc >= 8 && !(argc % 2), "pack requires input, output, --shape and --error");
    gf_options p = parse_options(argc - 4, argv + 4);
    Input src(argv[2]);
    size_t n = samples(p);
    auto raw = floats(src, n);
    gf_buffer *ptr = nullptr;
    check(gf_encode(raw.get(), n, &p, &ptr));
    Buffer b(ptr, gf_buffer_free);
    gf_info meta{};
    check(gf_get_info(gf_buffer_data(ptr), gf_buffer_size(ptr), &meta));
    save(argv[3], gf_buffer_data(ptr), gf_buffer_size(ptr));
    info(meta);
}
void tile(Input &src, const gf_info &meta, uint32_t id, const Char *out) {
    std::vector<Byte> dir(meta.index_bytes);
    src.read(dir.data(), dir.size());
    gf_reader *ptr = nullptr;
    check(gf_open(dir.data(), dir.size(), &ptr));
    Reader reader(ptr, gf_close);
    gf_tile_info part{};
    check(gf_locate(ptr, id, &part));
    require(!seek_file(src.f.get(), int64_t(part.offset), SEEK_SET), "cannot seek to tile");
    std::vector<Byte> payload(part.bytes);
    src.read(payload.data(), payload.size());
    std::vector<float> values(part.values);
    check(gf_decode_tile(ptr, id, payload.data(), payload.size(), values.data(), values.size()));
    save(out, values.data(), values.size() * 4);
    std::printf("{\"id\":%u,\"origin\":", id);
    print_shape(part.origin, meta.rank);
    std::printf(",\"shape\":");
    print_shape(part.shape, meta.rank);
    std::printf(",\"offset\":%llu,\"bytes\":%u}\n", (unsigned long long)part.offset, part.bytes);
}

int cli(int argc, Char **argv) {
    if (argc < 2 || word(argv[1]) == "--help") {
        usage();
        return 0;
    }
    auto cmd = word(argv[1]);
    if (cmd == "--version" && argc == 2) {
        std::printf("GridFurl %s (format v%u)\n", GF_VERSION_STRING, GF_FORMAT_VERSION);
        return 0;
    }
    if (cmd == "pack") {
        pack(argc, argv);
        return 0;
    }
    require(argc >= 3, "an input file is required");
    Input src(argv[2]);
    auto meta = src.header();
    if (cmd == "info" && argc == 3) {
        info(meta);
        return 0;
    }
    if (cmd == "tile" && argc == 5) {
        tile(src, meta, number(word(argv[3])), argv[4]);
        return 0;
    }
    require((cmd == "verify" || cmd == "unpack") &&
                (argc == 4 || (argc == 6 && word(argv[4]) == "--threads")),
            "invalid command or arguments, see --help");
    unsigned threads = argc == 6 ? number(word(argv[5])) : 1;
    require(meta.values <= SIZE_MAX / 4 && src.length <= SIZE_MAX, "array too large for this build");
    std::vector<Byte> data(size_t(src.length));
    src.read(data.data(), data.size());
    std::unique_ptr<float[]> out(new float[size_t(meta.values)]);
    check(gf_decode(data.data(), data.size(), out.get(), size_t(meta.values), threads));
    if (cmd == "unpack")
        save(argv[3], out.get(), size_t(meta.values) * 4);
    else {
        Input ref(argv[3]);
        require(ref.length == 4 * meta.values, "reference size mismatch");
        Metrics result;
        std::vector<float> buf(1u << 18);
        for (size_t pos = 0; pos < meta.values; pos += buf.size()) {
            auto m = std::min(buf.size(), size_t(meta.values) - pos);
            ref.read(buf.data(), 4 * m);
            result.add(buf.data(), out.get() + pos, m, meta.max_error);
        }
        result.report();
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
    return cli(argc, argv);
} catch (const std::exception &e) {
    std::fprintf(stderr, "gridfurl: %s\n", e.what());
    return 1;
}
