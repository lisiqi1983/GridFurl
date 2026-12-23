# GridFurl

[![CI](https://github.com/lisiqi1983/GridFurl/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/lisiqi1983/GridFurl/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/lisiqi1983/GridFurl?color=006d63)](https://github.com/lisiqi1983/GridFurl/releases)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
[简体中文](README.zh-CN.md)

**Compress Float32 grids and read just the part you need.** GridFurl stores a 1D, 2D or 3D array in a tiled `.gfz` file. Choose a pointwise absolute error limit or preserve every bit. A single reader handles all three profiles and both accuracy modes.

[**Try the offline viewer**](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0.html) · [Download v0.1.0](https://github.com/lisiqi1983/GridFurl/releases/tag/v0.1.0) · [User guide](docs/usage.md) · [Format](docs/format.md) · [Benchmarks](docs/benchmarks.md) · [Architecture](https://lisiqi1983.github.io/GridFurl/architecture.html)

[![Synthetic mountain temperatures in GridFurl with a selected location, file sizes and measured errors](docs/viewer.png)](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0.html)

Open the downloaded HTML file locally. Switch between original values, decoded values and absolute error. The example uses a smooth synthetic field. Its compression ratio is specific to that example. Files you open stay on your device.

## Get started

| Package | Contents |
|---|---|
| [Windows x64](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0-windows-x64.zip) | Standalone CLI, benchmark, C library and NumPy binding |
| [Linux x64](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0-linux-x64.tar.gz) | CLI, shared C library and NumPy binding |
| [Linux ARM64](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0-linux-arm64.tar.gz) | Static CLI, tested under QEMU |
| [Browser](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0-web.zip) | WebAssembly decoder and ES module with HTTP range and local file readers |

[Source archive](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0-src.zip) · [SHA-256 checksums](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/SHA256SUMS.txt)

### Python

Install NumPy and run Python from the extracted x64 package's `lib` directory. This example writes an array and reads one series without decoding the entire file.

```python
from pathlib import Path
from tempfile import TemporaryDirectory
import numpy as np
import gridfurl as gf

a = np.arange(48 * 72 * 24, dtype=np.float32).reshape(48, 72, 24)
a = (a % 131) / np.float32(10)
with TemporaryDirectory() as folder:
    path = Path(folder) / "air.gfz"
    path.write_bytes(gf.encode(a, max_error=0.05, level="balanced"))
    with gf.Reader(path) as r:
        series = r[12, 23, :]
        assert np.max(np.abs(series.astype("f8") - a[12, 23, :])) <= 0.05
        print(series.shape)  # (24,)
```

### Command line

The CLI expects headerless little-endian Float32 data in C order. The last dimension varies fastest. Use the actual shape and bound for your input and choose new output filenames. On Windows, run `.\bin\gridfurl.exe` in PowerShell.

```sh
./bin/gridfurl pack field.f32 field.gfz --shape 721x1440x504 --error 0.25 --threads 6
./bin/gridfurl info field.gfz
./bin/gridfurl verify field.gfz field.f32
./bin/gridfurl unpack field.gfz decoded.f32
```

`verify` decodes and compares every value with the original. The [guide](docs/usage.md#cli) includes a runnable example that generates its own input.

### Browser

Serve the two files from the Web package together. Let the data server return unmodified `.gfz` byte ranges. [Deployment and memory limits](docs/usage.md#browser)

```js
import {compile, openRemote} from './gridfurl.mjs';

const mod = await compile();
const field = await openRemote(mod, '/data/field.gfz');
const series = await field.getSeries(12, 23);
```

The optimized Wasm reader and JavaScript module total **6,502 bytes with gzip**. On a measured 504-step temperature field, the reader fetched an 87,561-byte prefix, then a median of 10.63 KB per location in one range request. [Measurement details](docs/benchmarks.md#web-delivery)

## Choose an error bound

- Use `--error 0` for bit-exact Float32 reconstruction, including signed zeros and NaN payloads.
- A positive limit applies to each finite input in its original units. Validate downstream quantities such as rankings, sums and thresholds separately. Nonfinite inputs keep their bits.
- Start with `balanced`. Use `fast` for frequent writes or try `compact` when extra encoding time is acceptable.

On four full weather fields totaling 8.37 GB of Float32 values, the complete balanced files occupied **152.53 MB** at a 0.25 limit in each field's units, or **590.86 MB** in bit-exact mode. These arrays came from scaled integers and were used for tuning. The [report](docs/benchmarks.md) separates test conditions, fresh allocation, buffer reuse and comparisons with SPERR. Run [synthetic checks](tools/example_bench.py) or measure your own data before choosing a profile.

**Status** · v0.1.0 is an engineering preview. GFZ v1 is experimental. Keep original data for long-term archives. The encoder operates in memory. Store coordinates, timestamps, units and provenance in a separate manifest.

## Build and contribute

Use CMake, Ninja and a C++17 compiler with a GNU-style command line. The standard build has no external codec or GPU dependency.

```sh
cmake -S . -B out/native -G Ninja -DCMAKE_BUILD_TYPE=Release -DGRIDFURL_BUILD_BENCH=ON
cmake --build out/native
ctest --test-dir out/native --output-on-failure
```

[Build options](docs/usage.md#build) · [C API](include/gridfurl.h) · [C example](examples/minimal.c) · [Test vectors](tests/vectors.json) · [Contributing](CONTRIBUTING.md) · [Security](SECURITY.md) · [Changelog](CHANGELOG.md)

## License and citation

GridFurl is distributed under the [Apache License 2.0](LICENSE). See [NOTICE](NOTICE) and [third-party components](docs/dependencies.md). For research, cite the [version used](CITATION.cff) and record the profile, tile shape and error bound.
