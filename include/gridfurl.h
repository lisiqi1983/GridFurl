#ifndef GRIDFURL_H
#define GRIDFURL_H
#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) && defined(GF_SHARED)
#if defined(GF_BUILD)
#define GF_API __declspec(dllexport)
#else
#define GF_API __declspec(dllimport)
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define GF_API __attribute__((visibility("default")))
#else
#define GF_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define GF_VERSION_STRING "0.1.0"
#define GF_HEADER_SIZE 64u
#define GF_FORMAT_VERSION 1u

typedef enum {
    GF_OK = 0,
    GF_ARGUMENT = 1,
    GF_INVALID = 2,
    GF_CAPACITY = 3,
    GF_MEMORY = 4,
    GF_UNSUPPORTED = 5,
    GF_INTERNAL = 6
} gf_status;

typedef enum { GF_FAST = 0, GF_BALANCED = 1, GF_COMPACT = 2 } gf_level;

/* C-order arrays. Shape is right aligned to three axes (y, x, t).
   Example: a 2-D array with shape (100, 200) has dimensions {1,100,200}.
   All unused dimensions are 1. All tile dimensions may be zero together
   for automatic selection. For explicit tiles each side is 1..256 and
   their product is <= 65,536. A thread count of 0 means one worker. */
typedef struct {
    uint32_t rank, shape[3], tile[3];
    float max_error;
    uint32_t level, threads;
} gf_options;

typedef struct {
    uint32_t rank, shape[3], tile[3];
    float max_error;
    uint32_t tiles, index_bytes;
    uint64_t file_bytes, values;
} gf_info;

typedef struct {
    uint32_t origin[3], shape[3];
    uint64_t offset;
    uint32_t bytes, values;
} gf_tile_info;

typedef struct gf_reader gf_reader;
typedef struct gf_buffer gf_buffer;

GF_API const char *gf_message(gf_status status);
/* On success *out owns the encoded bytes until gf_buffer_free().
   Zero max_error requests exact storage. All counts are element counts. */
GF_API gf_status gf_encode(const float *input, size_t count, const gf_options *options, gf_buffer **out);
GF_API const uint8_t *gf_buffer_data(const gf_buffer *buffer);
GF_API size_t gf_buffer_size(const gf_buffer *buffer);
GF_API void gf_buffer_free(gf_buffer *buffer);

/* Inspect the first 64 bytes. Validates only the fixed header.
   gf_decode expects the complete file. Do not overlap input and output.
   Output is unspecified after any failure. */
GF_API gf_status gf_get_info(const void *data, size_t bytes, gf_info *info);
GF_API gf_status gf_decode(const void *data, size_t bytes, float *output, size_t capacity,
                           uint32_t threads);

/* Open requires the first info.index_bytes bytes and copies that prefix.
   A reader can be shared by concurrent gf_decode_tile calls.
   Tile IDs are zero based in row-major order. Supply exactly tile.bytes
   bytes beginning at tile.offset and a packed output of tile.values floats.
   For empty payloads the input may be NULL. */
GF_API gf_status gf_open(const void *index, size_t bytes, gf_reader **out);
GF_API gf_status gf_locate(const gf_reader *reader, uint32_t id, gf_tile_info *tile);
GF_API gf_status gf_decode_tile(const gf_reader *reader, uint32_t id, const void *payload, size_t bytes,
                                float *output, size_t capacity);
GF_API void gf_close(gf_reader *reader);

#ifdef __cplusplus
}
#endif
#endif
