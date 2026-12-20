# Contributing to GridFurl

Contributions and reports in English or Chinese are welcome. 欢迎用中文或英文提交问题、测试用例、文档和代码。请使用合成样本，并注明版本、平台、误差要求和复现步骤。

Please follow the [community code of conduct](CODE_OF_CONDUCT.md). 请遵守[社区行为准则](CODE_OF_CONDUCT.md#社区行为准则)。

## Before opening a change

- Use [Issues](https://github.com/lisiqi1983/GridFurl/issues) for a reproducible problem or a proposal. Use [private reporting](SECURITY.md) for security concerns.
- For a new bitstream feature, describe the bytes, decoder cost and behavior on invalid input before investing in an implementation.
- Keep patches focused. Use the existing style and [.clang-format](.clang-format). Include a regression test. Update the English and Chinese guides when usage changes.
- Use small synthetic inputs you can share. Exclude raw research data, credentials, private paths, build artifacts and large generated files.

## Local checks

Start in the repository root. Use a C++17 GCC or Clang toolchain, CMake 3.20+, Ninja, Python 3.9+ and NumPy. The [user guide](docs/usage.md#build) covers Windows and additional build options.

```sh
cmake -S . -B out/shared -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DGRIDFURL_BUILD_BENCH=ON
cmake --build out/shared
ctest --test-dir out/shared --output-on-failure
python tests/test_python.py
python tests/docs.py out/shared/gridfurl
python tools/example_bench.py out/shared/gridfurl_bench --threads 2
```

See [release builds](docs/release-builds.md) for the toolchains, build commands and checks used for distributed packages.

For browser changes, run the [WebAssembly and viewer checks](docs/usage.md#browser). The [CI workflow](.github/workflows/ci.yml) shows the exact build matrix, portable sanitizer configuration and browser setup. Document which checks you ran.

## Correctness and performance

1. Compare decoded Float32 values against the original. Check every finite sample against its bound. Check bit patterns in exact mode and for nonfinite values. Include partial tiles, constants and incompressible input.
2. Keep the [byte specification](docs/format.md), [independent reference reader](tests/spec_reader.py), [fixed vectors](tests/vectors.json) and browser decoder consistent. Explain any required version change.
3. Measure complete files including headers and indexes. Report input shape and type, error limit, tile shape, profile, hardware, compiler, thread count, warm-up and repetitions. Separate encode and decode times. State whether timings include I/O and allocation.
4. For browser changes, report the combined Wasm and JavaScript download, prefix size and bytes per query separately. The [benchmark notes](docs/benchmarks.md) describe the baseline.

## Licensing

Please submit only work you have the right to contribute. Contributions are governed by section 5 of the [Apache License 2.0](LICENSE). Document any new dependency, its origin and its license in [the component list](docs/dependencies.md).
