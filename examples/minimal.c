/* C11 example. Compile against the GridFurl library. */
#include "gridfurl.h"
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    enum { H = 97, W = 125, N = H * W };
    float input[N], result[N];
    for (int i = 0; i < N; i++)
        input[i] = (float)((i / W) * (i % W)) / 1000.0f;

    gf_options opt = {2, {1, H, W}, {0, 0, 0}, 0.01f, GF_BALANCED, 1};
    gf_buffer *file = NULL;
    gf_status rc = gf_encode(input, N, &opt, &file);
    if (rc != GF_OK) {
        fprintf(stderr, "%s\n", gf_message(rc));
        return EXIT_FAILURE;
    }
    size_t size = gf_buffer_size(file);
    rc = gf_decode(gf_buffer_data(file), size, result, N, 1);
    gf_buffer_free(file);
    if (rc != GF_OK) {
        fprintf(stderr, "%s\n", gf_message(rc));
        return EXIT_FAILURE;
    }
    double peak = 0;
    for (int i = 0; i < N; i++) {
        double v = (double)input[i] - result[i];
        if (v < 0)
            v = -v;
        if (!(v <= opt.max_error))
            return EXIT_FAILURE;
        if (v > peak)
            peak = v;
    }
    printf("%zu bytes -> %zu bytes, maximum error %.8g\n", sizeof input, size, peak);
    return EXIT_SUCCESS;
}
