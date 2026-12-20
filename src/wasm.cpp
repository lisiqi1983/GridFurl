// One instance owns one immutable directory and one reusable tile buffer.
// The host stages bytes after the heap base. Offsets are exact in a JS number.
#include "file.hpp"
using namespace gf;

static Model tables[MODELS];
static Index index_data;
static Scratch scratch;
static float values[MAX_N];
static bool valid;
extern "C" {
extern u8 __heap_base[];
static unsigned room() {
    return unsigned(__builtin_wasm_memory_size(0) * 65536u - uintptr_t(__heap_base));
}
__attribute__((export_name("input"))) u8 *input_ptr() {
    return __heap_base;
}
__attribute__((export_name("header"))) unsigned inspect_header() {
    valid = false;
    return room() >= HEADER && index_data.parse(__heap_base, HEADER) ? index_data.size : 0;
}
__attribute__((export_name("open"))) unsigned open_grid(unsigned bytes) {
    valid = bytes <= room() && index_data.open(__heap_base, bytes, tables, MODELS);
    return valid ? index_data.count : 0;
}
__attribute__((export_name("offset"))) double position(unsigned i) {
    if (!valid || i > index_data.count)
        return -1;
    return double(i == index_data.count ? index_data.bytes : index_data.offset(i));
}
__attribute__((export_name("tile"))) float *read_tile(unsigned i, unsigned bytes) {
    if (!valid || i >= index_data.count || bytes > room() - index_data.size)
        return nullptr;
    auto d = index_data.shape(i);
    if (!index_data.decode(i, __heap_base + index_data.size, bytes, values, Strides::packed(d), scratch))
        return nullptr;
    return values;
}
}
