# Dependencies, notices and data

[Overview](../README.md) · [GridFurl license](../LICENSE) · [Attribution](../NOTICE) · [Building from source](usage.md#build)

GridFurl's codec, interfaces and examples are distributed under Apache-2.0. Other components retain their own licenses. This inventory describes the v0.1.0 distributions. Check the files in the specific archive you redistribute, since a different toolchain or linkage can change the runtime components.

## What ships

| Distribution | Runtime components and notices |
|---|---|
| Source | C11 and C++17 sources, Python and browser interfaces, tests, synthetic examples and documentation. No external codec source is vendored. |
| Windows x64 | Built with [MSYS2 UCRT64](https://www.msys2.org/) and GCC. The standalone programs and DLL include toolchain runtime code. See `licenses/crt` and `licenses/winpthreads` for MinGW-w64 notices, and `licenses/gcc-libs` for the [GCC runtime terms](https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html), including the GCC Runtime Library Exception. Windows supplies the system runtime. |
| Linux x64 | Built with Clang on Ubuntu 24.04. Keep the bundled GridFurl shared library beside the installation. The host supplies glibc, libstdc++ and the platform runtime. See `licenses/gcc-libs` for GCC runtime notices. |
| Linux ARM64 | A static CLI built with [Zig 0.14.1](https://github.com/ziglang/zig/tree/0.14.1/lib). The `licenses` directory includes the Zig MIT notice, musl copyright and license information, and the LLVM libc++, libc++abi and libunwind notices with their exceptions. |
| Web decoder | A freestanding Wasm module and a JavaScript ES module, each also supplied as a gzip transport variant. Requires a browser or compatible host with WebAssembly. No secondary decoder or dictionary is downloaded. |
| Offline viewer | A self-contained HTML file with an embedded GridFurl decoder, synthetic array and license text. It runs locally. |

## Tools and optional dependencies

- The native build uses [CMake](https://cmake.org/), a C++17 compiler with a GNU-style command line and the platform threading facilities. [Ninja](https://ninja-build.org/) is the generator in the examples.
- The Python interface uses the standard library's `ctypes` and [NumPy](https://numpy.org/). Install NumPy separately. The C and command-line interfaces do not use Python.
- The web build uses [Clang and LLD](https://llvm.org/). [Binaryen](https://github.com/WebAssembly/binaryen) and [esbuild](https://esbuild.github.io/) can reduce transferred size. [Node.js](https://nodejs.org/) and [Playwright](https://playwright.dev/) are development and test tools.
- The optional [comparison program](../tools/compare_sperr.cpp) uses a separately installed [SPERR](https://github.com/NCAR/SPERR) library and OpenMP. Only the comparison target links to SPERR. The results report specifies the measured configuration. No SPERR library is included in the releases.

## Data

The [measurement report](benchmarks.md) and its tables describe tests on local inputs. They contain summary measurements, fingerprints and configuration information. The original weather data remains with its providers and is excluded from this distribution. GridFurl's license does not grant rights to external datasets. Use the [synthetic cases](../tools/example_bench.py) to reproduce the public examples or evaluate input that you have permission to use.

## 中文说明

本项目源码、接口和示例使用 Apache-2.0。各预编译包按实际使用的运行库附带声明，重新分发时请保留相应文件。NumPy 由 Python 用户另行安装。SPERR 仅供可选的对比程序使用，常规编解码无需下载 SPERR、模型或字典。气象实测仅公开方法、汇总指标和文件指纹，原始数据未随项目发布。演示和公开自测使用合成数据。
