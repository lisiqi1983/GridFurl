# Building the v0.1.0 packages

[Release](https://github.com/lisiqi1983/GridFurl/releases/tag/v0.1.0) · [User guide](usage.md) · [Component and license inventory](dependencies.md) · [CI run](https://github.com/lisiqi1983/GridFurl/actions/runs/50628107211)

The release uses commit [13988e5](https://github.com/lisiqi1983/GridFurl/commit/13988e5e1404c014d02303a611895fd6d50f5cc8). Use a fresh checkout of the tag, or unpack the checksummed source archive. Commands below start at its root. The builds target little-endian platforms with IEEE binary32. Keep default floating-point behavior and leave host-specific tuning off.

```sh
git clone --branch v0.1.0 --depth 1 https://github.com/lisiqi1983/GridFurl.git
cd GridFurl
```

## Windows x64

The release used GCC 16.2.0 in a MinGW-w64 UCRT64 environment. Build the standalone programs and shared library separately.

```sh
cmake -S . -B out/native -G Ninja -DCMAKE_BUILD_TYPE=Release -DGRIDFURL_BUILD_BENCH=ON
cmake --build out/native
ctest --test-dir out/native --output-on-failure
cmake -S . -B out/shared -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DBUILD_TESTING=OFF
cmake --build out/shared
python tests/test_python.py
```

Take `gridfurl.exe` and `gridfurl_bench.exe` from `out/native`. The DLL and import library are `out/shared/libgridfurl.dll` and `out/shared/libgridfurl.dll.a`. Both executables can run independently of the DLL.

## Linux x64

The release used Clang 18.1.3 on Ubuntu 24.04 with the host C++ standard library. The installed CLI locates the shared library relative to the executable.

```sh
CC=clang-18 CXX=clang++-18 cmake -S . -B out/shared -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DGRIDFURL_BUILD_BENCH=ON
cmake --build out/shared
ctest --test-dir out/shared --output-on-failure
python tests/test_python.py
cmake --install out/shared --strip --prefix "$PWD/out/install"
out/install/bin/gridfurl --version
```

Use the installed `bin/gridfurl` and `lib/libgridfurl.so` together. Both x64 packages include `include/gridfurl.h`, `examples/minimal.c` and a copy of `python/gridfurl.py` under `lib`. The [C examples](usage.md#run-the-c-example-from-the-x64-packages) show how to link against these files.

## Static Linux ARM64 CLI

The static CLI uses Zig 0.14.1 as a cross-compiler for AArch64 Linux with musl. The same flags work for the round-trip test. Under Linux with user-mode QEMU installed, use the emulator for functional checks.

```sh
mkdir -p out/arm64
for target in src/cli tests/roundtrip; do
  zig c++ -std=c++17 -target aarch64-linux-musl -O3 -s -fno-fast-math -ffp-contract=off -fwrapv -Iinclude -pthread src/gridfurl.cpp src/kernel.cpp "$target.cpp" -o "out/arm64/$(basename "$target")"
done
qemu-aarch64-static out/arm64/roundtrip
qemu-aarch64-static out/arm64/cli --version
```

Package `out/arm64/cli` as `bin/gridfurl` with execute permission. The release checks used QEMU on the static executable. CI also built and tested the code natively on an ARM64 runner. These checks establish functionality. Performance results in the [measurement report](benchmarks.md) are for the stated x86-64 system.

## WebAssembly and HTML

The measured Web package used Clang 18.1.3 targeting wasm32 at `-Os`, wasm-ld 21.1.8, Binaryen 132 and esbuild 0.27.7. Supply executable paths when these programs are outside the search path. Node.js runs the conformance test and assembles the bilingual viewer. Substitute the actual native CLI path for your build.

```sh
python tools/build_web.py --clang clang++-18 --ld wasm-ld --wasm-opt wasm-opt --esbuild esbuild
node tests/web.mjs out/shared/gridfurl out/web
node examples/build_demo.mjs out/shared/gridfurl out/web out/GridFurl.html
```

The Web package includes `gridfurl.mjs`, `gridfurl.wasm` and their gzip variants. The four measured hashes are under `assets` in [results.json](results.json). The separate HTML download embeds its own decoder, a synthetic example and the license text. The viewer test in the [workflow](../.github/workflows/ci.yml) covers Chromium and WebKit at four viewport widths, including 320 pixels. It uses desktop engines.

## Checking the release

- Compare full file hashes against [SHA256SUMS.txt](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/SHA256SUMS.txt) from the same tag. The six entries cover four platform archives, the project source zip and the HTML viewer. GitHub generates two additional source downloads independently.
- The source zip uses `git archive --format=zip --prefix=GridFurl-0.1.0/ --output=GridFurl-0.1.0-src.zip v0.1.0`. Compare extracted files when checking another archive of the same commit. Compiler versions, runtime libraries, gzip implementations, timestamps and archive metadata can affect binary hashes.
- Test unpacked binaries outside the build directories. The release checks included the command line, C and Python examples, the browser module, and comparing encoded bytes across Windows x64, Linux x64 and the static ARM64 build for a 39 × 41 × 37 test array at limits of 0 and 0.25.
- Keep [LICENSE](../LICENSE), [NOTICE](../NOTICE) and the applicable [runtime notices](dependencies.md) with redistributions. Use a clean tree to avoid packaging local paths, data or intermediate files.
