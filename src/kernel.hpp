#pragma once
#include "gridfurl.h"
#include <vector>

// No ISA-dependent type crosses this boundary. An optimized build retains
// the generic implementation and selects a kernel once per whole archive.
struct Kernels {
    std::vector<uint8_t> (*encode)(const gf_options &, const float *);
    gf_status (*decode)(const uint8_t *, size_t, float *, size_t, unsigned);
};
extern const Kernels portable_kernels;
extern const Kernels avx2_kernels;
