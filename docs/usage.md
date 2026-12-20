# Using and building GridFurl

[Overview](../README.md) · [简体中文](usage.zh-CN.md) · [Download v0.1.0](https://github.com/lisiqi1983/GridFurl/releases/tag/v0.1.0) · [Byte format](format.md) · [Release builds](release-builds.md)

## Start with a release

Extract the archive for your operating system. In the extracted directory run `.\bin\gridfurl.exe --version` in PowerShell or `./bin/gridfurl --version` on Linux. The Linux x64 binaries require glibc symbol versions through `GLIBC_2.34` and a libstdc++ providing `GLIBCXX_3.4.22` and `CXXABI_1.3.13`. Build from source on older systems. Keep its `bin` and `lib` directories together. The Linux ARM64 package contains a static CLI.

The x64 packages include a C header, a shared library, `gridfurl.py` and a C example. For Python install NumPy and run from the package's `lib` directory or add it to `PYTHONPATH`. For a source build use `python/` and `out/shared` as described below. Source build instructions start in the repository root.

Compare package hashes with `SHA256SUMS.txt` from the same release. Use `Get-FileHash -Algorithm SHA256` in PowerShell or `sha256sum` on Linux. The command-line programs return zero on success.

## Build

Use CMake 3.16 or later (3.20 or later for the `ctest --test-dir` syntax below), GCC or Clang with the GNU command-line interface and a C++17 standard library. On Windows use a MinGW-w64 UCRT toolchain. The commands below use Ninja. Remove the generator option if the default generator already uses a supported toolchain.

```sh
cmake -S . -B out/native -G Ninja -DCMAKE_BUILD_TYPE=Release -DGRIDFURL_BUILD_BENCH=ON
cmake --build out/native
ctest --test-dir out/native --output-on-failure
```

The native build needs no external compression library, GPU toolkit or model download. Supported x86-64 builds select an accelerated kernel at runtime on CPUs with AVX2, BMI, BMI2, SSE4.2 and POPCNT. Other CPUs use the portable implementation. The browser has a separate single, scalar WebAssembly build.

- `-DGRIDFURL_DISPATCH=OFF` builds only the generic kernel.
- `-DGRIDFURL_TUNE_LOCAL=ON` targets the build host. Use the default for distribution.
- `-DBUILD_SHARED_LIBS=ON` builds a shared C library for Python and other languages.
- `-DGRIDFURL_SANITIZE=ON` enables AddressSanitizer and UndefinedBehaviorSanitizer with a supporting toolchain.
- `-DGRIDFURL_BUILD_BENCH=ON` adds `gridfurl_bench`.
- `-DGRIDFURL_COMPARE_SPERR=ON` enables an optional [comparison program](benchmarks.md#commands) with an external OpenMP build of SPERR. This is disabled by default.

Use `python tools/example_bench.py out/native/gridfurl_bench --threads 6` with NumPy to verify 18 small synthetic cases. Temporary inputs are removed on exit.

## CLI

With a prebuilt x64 package, replace `out/native/gridfurl` below with `./bin/gridfurl` or `.\bin\gridfurl.exe`. To generate the example, use Python 3.

The input is headerless, little-endian IEEE binary32 in C order, with the rightmost dimension varying fastest. Replace the example shape and bound with the correct values for your data. All output paths must be new.

```sh
python -c "import struct; open('wave.f32','xb').write(struct.pack('<4096f', *(i%128/8 for i in range(4096))))"
out/native/gridfurl pack wave.f32 wave.gfz --shape 64x64 --error 0.05 --tile 32x32
out/native/gridfurl info wave.gfz
out/native/gridfurl verify wave.gfz wave.f32
out/native/gridfurl tile wave.gfz 0 first-tile.f32
out/native/gridfurl unpack wave.gfz restored.f32
```

`verify` decodes the archive and compares it to the supplied input. It reports the finite and special counts, peak absolute error, RMSE and signed mean error. `info` reads the first 64 bytes and checks the length against the file on disk. A successful `info` does not validate individual payloads. Use `--threads N` on pack, unpack and verify. The default is one worker. Windows executable names end in `.exe`.

## C and Python

The public C ABI is [include/gridfurl.h](../include/gridfurl.h). See [examples/minimal.c](../examples/minimal.c) for ownership and error checking. An indexed C reader copies the prefix and may be shared by concurrent tile decodes. Keep its lifetime longer than those calls.

### Run the C example from the x64 packages

Run these commands in the extracted package root. The example encodes a 97 × 125 matrix, decodes it and checks every sample against an absolute error limit of 0.01. It needs no input files.

On Windows, use PowerShell with MinGW-w64 GCC available. Building the example in `lib` puts it beside the DLL.

```powershell
gcc -std=c11 -DGF_SHARED -Iinclude examples/minimal.c lib/libgridfurl.dll.a -o lib/minimal.exe
.\lib\minimal.exe
```

On Linux, the executable below looks for the shared library in `lib` relative to its own location.

```sh
cc -std=c11 -Iinclude examples/minimal.c -Llib -lgridfurl -Wl,-rpath,'$ORIGIN/lib' -o minimal
./minimal
```

### Build the library for Python

From the source repository root, run the following commands with NumPy installed.

```sh
cmake -S . -B out/shared -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON
cmake --build out/shared
python tests/test_python.py
```

The Python module requires NumPy. Put `python/` on the import path and place the shared library beside `gridfurl.py`, build in `out/shared`, or set `GRIDFURL_LIBRARY` to the library file. Inputs must already be Float32.

```python
from pathlib import Path
import numpy as np
import gridfurl as gf

a = np.sin(np.arange(37 * 57 * 120, dtype=np.float32) / np.float32(97)).reshape(37, 57, 120)
blob = gf.encode(a, 0.01, level="balanced", threads=4)
with Path("sample.gfz").open("xb") as f:
    f.write(blob)
with gf.Reader("sample.gfz") as r:
    series = r[12, 23, :]
    region = r[4:18, 3:27, 24:48]
    print(r.info, series.shape, region.shape)
b = gf.decode(blob, threads=4)
assert np.max(np.abs(a.astype("f8") - b)) <= 0.01
```

Python integer indexing, negative indices, ellipsis and unit-step slices read only overlapping tiles. Use one file reader per thread. Full Python decode and window reads default to a 2 GiB output limit, adjustable via `max_bytes`.

## Browser

```sh
python tools/build_web.py
node tests/web.mjs out/native/gridfurl out/web
node examples/build_demo.mjs out/native/gridfurl out/web out/GridFurl.html
```

The build needs Python 3.9+, Clang with the wasm32 target and `wasm-ld`. The last two commands use Node.js with built-in fetch. Open the generated HTML directly for a self-contained interactive example with no network requests. For an optional UI regression test, run `node tests/viewer.cjs` with a development installation of `playwright-core` and its Chromium and WebKit browsers. An optional `--esbuild PATH --wasm-opt PATH` reduces delivery size. The two generated assets can be served independently and cached across datasets. `node tools/bench_web.mjs air.gfz out/web air.f32` measures reading 512 random last-axis series and compares them to the original data. Serve the `.gz` versions using the matching HTTP Content-Encoding header.

```js
import {compile, openRemote} from './gridfurl.mjs';

const module = await compile();
const field = await openRemote(module, '/data/temperature.gfz');
const hourly = await field.getSeries(12, 23);
const first = await field.getTile(0);
```

`open(module, bytes)` reads a complete in-memory archive. `openBlob(module, file)` opens a local File or Blob by slicing it. `decode(maxBytes)` requires a complete in-memory archive and defaults to a 512 MiB output limit. JavaScript dimensions are always normalized to three entries. Use `reader.rank` to tell vectors, matrices and volumes apart. For large decodes, run the same module in a Web Worker.

For random network reads, serve `.gfz` at an immutable URL with byte ranges and no HTTP content transformation. Return `206` with an accurate `Content-Range` and expose that header for cross-origin requests. The initial request fetches up to 16 KiB. An additional request completes a larger index. Adjacent time blocks are grouped up to 4 MiB per request. A server returning `200` to the first request falls back to a complete download. This may be expensive on mobile.

## Design and limits

- One prefix holds a page index, per-tile lengths, CRC32C checksums and up to sixteen learned probability models. There is no external dictionary.
- An integer refinement grid, selectable differences, runs of zeros and two interleaved entropy states reconstruct the tile. The encoder can pick different admissible quantization levels without adding a new decoder path.
- In exact mode the writer tests whether a tile originated from scaled integer measurements. It accepts that representation only after a bitwise check, preserving exceptions as literals. Other tiles use binary32 word planes or raw bytes.
- Whole-file encoding is an in-memory operation. The source, intermediate event buffers and result may all be resident. Full decoding needs the destination array. Use indexed reads for large archives.
- Tile sides are at most 256 and their product is at most 65,536. A file can contain at most 2²⁷ tiles. The browser accepts indexes up to 60 MiB within a 64 MiB Wasm memory limit. JavaScript inputs, cached results and final outputs are additional.
- Numeric targets require little-endian IEEE binary32, normal subnormal handling and round-to-nearest. Keep contraction and fast-math disabled. Store units, coordinates, timestamps, physical bounds and provenance in a separate manifest.
- Checksums detect accidental corruption. Validate resource limits and the provenance of untrusted input. This is an engineering preview.

The [format specification](format.md) and [independent test reader](../tests/spec_reader.py) describe interoperability. The [benchmark notes](benchmarks.md) separate repeated decode, fresh allocation, random tile latency, and browser download size.
