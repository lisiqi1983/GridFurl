# GridFurl 0.1.0 measurements

[Overview](../README.md) · [中文说明](../README.zh-CN.md) · [All 18 native runs, hashes and timings](results.json) · [Paired CPU runs](paired.csv)

The four-field run reduced 8,372,367,360 bytes of Float32 data to **152,531,911 bytes** at a pointwise absolute limit of 0.25 in each field's own units. Bit-exact mode took **590,855,867 bytes**. These numbers include the directory, checksums, probability tables and all payloads. No external dictionary or second compression step was used.

## Choosing a profile

The first two numeric columns aggregate all four arrays. The remaining columns describe the full 2 m temperature array. Encoding used six threads. Times are in seconds and throughput is in decimal GB/s of raw Float32 output. Decoding here uses an existing destination buffer.

| Profile | Four files, bytes | Ratio | Temperature, bytes | Ratio | Encode s | Decode 1T | Decode 6T |
|---|---:|---:|---:|---:|---:|---:|---:|
| fast | 156,796,188 | 53.40× | 35,042,828 | 59.73× | 0.968 | 4.32 | 18.52 |
| balanced | 152,531,911 | 54.89× | 33,887,815 | 61.77× | 1.063 | 4.11 | 17.21 |
| compact | 148,618,359 | 56.33× | 32,867,717 | 63.68× | 6.820 | 4.75 | 19.74 |
| lossless | 590,855,867 | 14.17× | 154,621,194 | 13.54× | 2.698 | 2.06 | 10.19 |

The three positive-error rows share the 0.25 limit. The final row uses `balanced` with `--error 0`. Exact reconstruction applies to the Float32 arrays obtained by reading the source files. Rounding or quantization that occurred before that stage is irreversible.

* `fast` is intended for frequent regeneration. `balanced` is the default. `compact` explores six schedules and spends more time choosing coefficients. The file has no profile flag. All configurations use one reader.
* These inputs originate from fixed-interval measurements. A reversible integer representation works especially well here. Arbitrary Float32 fields can behave very differently, particularly in exact mode.
* The 946,736,200 bytes of source `.om` files already use compression. The lossless result saves 37.59% of that byte count while preserving the expanded Float32 words. The GFZ files contain arrays only. They do not replace any external metadata or reproduce the source containers byte for byte.

## Direct CPU comparison with SPERR

[Reproduction program](../tools/compare_sperr.cpp) · [All six rounds](paired.csv)

Temperature only. Both methods receive identical Float32 input and allocate a new output for **every** timed decode. Six workers encode. Decoding runs with one and six workers, alternating the order. The table reports median wall seconds over five randomized rounds after warm-up. Error calculation, source I/O, result inspection and freeing the output are outside the timed calls. Every output from every run is checked against all 523,272,960 original samples.

| Method | Limit | Bytes | Peak | RMSE | Signed mean | Encode 6T s | Decode 1T s | Decode 6T s |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| SPERR | 0.25 | 51,525,167 | 0.250000 | 0.065543 | -0.00000343 | 5.550 | 11.983 | 4.305 |
| balanced | 0.25 | 33,887,815 | 0.250000 | 0.101464 | +0.00020197 | 1.226 | 0.967 | 0.195 |
| balanced-tight | 0.15 | 50,907,716 | 0.149997 | 0.064900 | +0.00056765 | 1.602 | 0.907 | 0.217 |
| compact-tight | 0.15 | 49,656,916 | 0.149997 | 0.063147 | +0.00057018 | 8.436 | 0.987 | 0.221 |

* **Equal pointwise bound.** At 0.25, GridFurl balanced takes 34.23% fewer bytes. SPERR has lower RMSE and lower absolute mean bias. The measured median decode speedup is 12.39× at one thread and 22.08× at six threads.
* **Similar RMSE.** The rows labeled `-tight` are normal GridFurl profiles at 0.15. This tighter setting was selected after looking at the same field. Balanced takes 1.20% fewer bytes with RMSE 0.06490 versus 0.06554, encoding 3.47× and decoding 19.83× as fast at six threads. Compact takes 3.63% fewer bytes and costs more encoding time than SPERR. Both tighter profiles still have larger absolute mean bias. The requested 0.15 rounds down to binary32 0.149999991059.
* Only one array and one configuration of SPERR were tested. These results do not establish a general advantage. Accuracy depends on the target metric. For downstream ranking or physical calculations, also validate the quantity of interest.

The comparator uses the OpenMP-enabled SPERR 0.8.5 C API, mode 3 with pointwise bound 0.25, dimensions (504,1440,721) in its fastest-first convention, and preferred chunks of 256³. GridFurl uses default 17×33×112 tiles in slowest-first order. This is an application-level comparison with each implementation's layout. No read latency from local storage or a network is included.

## Prior internal formats

[Reusable buffer trials](legacy-reuse.csv) · [Fresh allocation trials](legacy-fresh.csv)

A separate local harness interleaves the prior OML and OMT readers with GridFurl on the same temperature data. Each measured column gives median GB/s at 1 and 6 threads. One warm-up, five measured rounds, alternating thread order, shuffled codec order. Each method's output CRC32C remained stable. The first output for each method was checked against the source. The old pipelines are initialized before timing. The GridFurl call includes opening the directory and validating checksums every time. The prior implementation and its files are outside this repository.

| Format | Bytes | Reused, 1T / 6T | Fresh, 1T / 6T |
|---|---:|---:|---:|
| OML-V3 | 86,010,868 | 3.64 / 15.84 | 2.79 / 9.95 |
| OMT-fast | 36,480,381 | 1.64 / 9.51 | 1.60 / 7.64 |
| OMT-layered | 33,874,964 | 0.31 / 1.64 | 0.36 / 1.73 |
| GridFurl-fast | 35,042,828 | 3.75 / 19.15 | — |
| GridFurl-balanced | 33,887,815 | 3.90 / 17.99 | 2.75 / 11.30 |
| GridFurl-compact | 32,867,717 | 3.75 / 18.76 | — |
| GridFurl-tight | 49,656,916 | 2.98 / 16.57 | 2.72 / 10.39 |

`GridFurl-tight` here means compact at 0.15. The other entries use 0.25. The OML and OMT variants regenerate the same values, with RMSE 0.103910 and mean error +0.002151. The prior fast file here is a separate optimized temperature archive. The previous four-field balanced and layered sets used 166,585,925 and 152,032,546 bytes respectively. GridFurl balanced saves 8.44% versus that balanced set and is 0.33% larger than the layered set. Compact saves 2.25% versus the layered set. Individual fields and error measures can rank differently.

## Field-level results

`temp` and `dew` are 2 m temperature and dew point. `windu` and `windv` are the two 10 m wind components. Bias is reconstructed minus input. The limit for `-tight` is 0.15. The error limit for `lossless` is zero. All other rows use 0.25. Enc and Dec are in GB/s, with reuse for decoding. The tile column reports the median and 95th percentile of 512 random in-memory locate-and-decode operations after opening the index, in microseconds.

| Field | Profile | Bytes | Index | Bits/value | Peak | RMSE | Bias | Enc 6T | Dec 1T | Dec 6T | Tile µs |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| temp | fast | 35,042,828 | 88,094 | 0.5357 | 0.2500000 | 0.103888 | +0.0001345 | 2.16 | 4.32 | 18.52 | 49.1 / 111.5 |
| temp | balanced | 33,887,815 | 87,561 | 0.5181 | 0.2500000 | 0.101464 | +0.0002020 | 1.97 | 4.11 | 17.21 | 66.6 / 181.1 |
| temp | compact | 32,867,717 | 88,269 | 0.5025 | 0.2500000 | 0.097189 | +0.0001263 | 0.31 | 4.75 | 19.74 | 61.3 / 133.1 |
| temp | lossless | 154,621,194 | 86,095 | 2.3639 | 0.0000000 | 0.000000 | +0.0000000 | 0.78 | 2.06 | 10.19 | 124.4 / 190.9 |
| temp | balanced-tight | 50,907,716 | 87,980 | 0.7783 | 0.1499970 | 0.064900 | +0.0005677 | 1.45 | 3.76 | 18.39 | 57.8 / 125.1 |
| temp | compact-tight | 49,656,916 | 88,198 | 0.7592 | 0.1499970 | 0.063147 | +0.0005702 | 0.27 | 2.97 | 15.88 | 88.4 / 254.4 |
| dew | fast | 42,226,907 | 87,461 | 0.6456 | 0.2500000 | 0.109043 | -0.0000636 | 1.86 | 3.54 | 17.71 | 50.4 / 102.4 |
| dew | balanced | 41,094,057 | 87,356 | 0.6283 | 0.2500000 | 0.106214 | -0.0000141 | 1.46 | 3.83 | 17.34 | 57.3 / 124.0 |
| dew | compact | 40,206,862 | 87,931 | 0.6147 | 0.2500000 | 0.103234 | -0.0000932 | 0.27 | 3.23 | 17.60 | 88.0 / 205.4 |
| dew | lossless | 176,926,212 | 86,524 | 2.7049 | 0.0000000 | 0.000000 | +0.0000000 | 0.69 | 1.94 | 9.68 | 145.6 / 206.0 |
| windu | fast | 40,256,390 | 86,335 | 0.6155 | 0.2500000 | 0.110770 | +0.0000672 | 2.14 | 2.97 | 14.78 | 60.6 / 106.2 |
| windu | balanced | 39,281,757 | 86,141 | 0.6006 | 0.2500000 | 0.108127 | +0.0000767 | 1.41 | 2.80 | 13.88 | 62.4 / 108.9 |
| windu | compact | 38,084,419 | 86,774 | 0.5822 | 0.2500000 | 0.105218 | -0.0000864 | 0.27 | 3.15 | 16.79 | 70.8 / 138.9 |
| windu | lossless | 130,724,857 | 85,757 | 1.9986 | 0.0000000 | 0.000000 | +0.0000000 | 0.89 | 2.36 | 10.51 | 113.0 / 166.9 |
| windv | fast | 39,270,063 | 86,515 | 0.6004 | 0.2500000 | 0.110736 | +0.0000849 | 1.84 | 2.82 | 16.45 | 60.1 / 105.1 |
| windv | balanced | 38,268,282 | 86,266 | 0.5851 | 0.2500000 | 0.108095 | +0.0000530 | 1.40 | 3.04 | 15.65 | 61.5 / 105.2 |
| windv | compact | 37,459,361 | 86,928 | 0.5727 | 0.2500000 | 0.104787 | -0.0000582 | 0.27 | 3.64 | 16.68 | 66.3 / 115.5 |
| windv | lossless | 128,583,604 | 85,660 | 1.9658 | 0.0000000 | 0.000000 | +0.0000000 | 0.94 | 2.38 | 12.49 | 111.5 / 156.0 |

## Web delivery

The measured build uses Clang 18.1.3 for wasm32 at `-Os`, wasm-ld 21.1.8, Binaryen 132 at `-O3` and esbuild 0.27.7. Both modules can be shared by all fields. The single scalar core uses WebAssembly bulk memory. No WebGPU, SIMD-specific alternative, data dictionary or runtime package needs downloading.

| Asset | Unencoded bytes | gzip level 9 bytes |
|---|---:|---:|
| Wasm reader | 8,511 | 4,491 |
| ES module with range and blob I/O | 4,186 | 2,011 |
| Both response bodies | **12,697** | **6,502** |

`getSeries` reads all 504 samples at a location. Querying 512 deterministic pseudo-random locations on the full temperature field gave the following costs. The reader fetched the prefix in two slices, then one contiguous span per query. The 16 warm-up queries are excluded. The script checked 258,048 returned values against the Float32 source for each profile.

| Profile | Prefix bytes | Payload median | Payload p95 | Median ms | p95 ms |
|---|---:|---:|---:|---:|---:|
| balanced | 87,561 | 10,627.5 | 52,901 | 0.828 | 1.424 |
| lossless | 86,095 | 75,669 | 147,563 | 2.012 | 2.562 |

[Web benchmark](../tools/bench_web.mjs) uses Node.js v24.14.1 on the same Windows machine, with a copying in-memory Blob adapter. No network latency, HTTP headers, disk, module compilation, rendering or reference check is included in the per-query timings. Byte counts vary by location and tile layout. The mobile layout has been tested in Chromium and WebKit at 320, 390, 768 and 1410 pixels using desktop engines. The measured times are not phone timings.

### Additional gzip

Using zlib 1.3.1 with gzip framing at level 9 on the **entire** temperature archive changes balanced from 33,887,815 to 33,822,552 bytes, a saving of 0.193%. Compact saves 0.190% and fast saves 0.189%. Gzip expands all four exact files slightly, including temperature from 154,621,194 to 154,655,732 bytes. Applying a second compression layer to a data file would also complicate byte-range reads.

The reason for testing scaled integers can be seen in a separate 640-tile temperature sample (40,212,480 values). An early exact encoder using two integer word planes produced 76,602,659 bytes. Gzip reduced that to 51,088,424. Detecting reversible fixed-point values reduced the GFZ file to 11,975,208 bytes, with gzip removing just 778 more. The exact decoder preserved the original bits for this sample. This is one diagnostic subset, not an extra field in the four-field totals.

## Reproduction and limits

* One Intel Core Ultra 9 275HX, Windows 11 x86-64, GCC 16.2.0 MinGW-w64 UCRT Release with runtime dispatch. Native trials were pinned to logical CPUs 10, 11, 12, 13, 22 and 23. The host had other workloads. Inspect individual timings in [results.json](results.json) and [paired.csv](paired.csv) for variability. ARM64 functional checks ran under QEMU. No GPU or ARM throughput is claimed.
* Local source set `era5_922` has four 721×1440×504 arrays. The original signed 16-bit measurements are expanded to Float32 by division by scale and subtraction of offset. Temperature uses scale 20, the others use 10, and all offsets are zero. No missing values occurred. The raw files are excluded. The source and expanded-array SHA-256 values are included in [results.json](results.json). This set was also used for parameter tuning.
* [Native benchmark](../tools/bench.cpp) uses a warm-up, five encode trials for fast and balanced with positive error, three for compact or exact, and five decodes per thread count. A full `gf_decode` includes header and index validation, table construction, tile CRCs, worker creation and reconstruction. Single-thread and parallel trials alternate. It audits a complete reconstruction separately. Timed buffers exclude disk access and destination allocation. Ratios use actual total file size. Aggregate bytes sum one complete file per field.
* The supplied [synthetic generator](../tools/example_bench.py) creates repeatable data and validates all three levels. In the balanced runs below, arbitrary finite Float32 words use the raw fallback and cost 216 bytes above the input. Smooth synthetic data can overstate real-world savings.

| Input | Shape | Limit | Bytes | Ratio | Nonfinite |
|---|---|---:|---:|---:|---:|
| triangle | 1×1×131071 | 0.01 | 21,596 | 24.27690× | 0 |
| surface | 1×769×1281 | 0.10 | 5,431 | 725.53047× | 0 |
| measurements | 97×193×120 | 0.25 | 21,974 | 408.94148× | 0 |
| measurements | 97×193×120 | 0.00 | 125,464 | 71.62278× | 0 |
| sparse | 97×193×120 | 0.25 | 28,211 | 318.53107× | 99,000 |
| random_words | 1×1024×1024 | 0.00 | 4,194,520 | 0.99995× | 0 |

### Commands

Build the main CLI and benchmark as described in the [README](../README.md). Substitute your actual shape and error limits. The following commands assume a working directory with `air.f32` and a Web build in `out/web`.

```sh
python tools/example_bench.py out/native/gridfurl_bench --threads 6
out/native/gridfurl_bench air.f32 --shape 721x1440x504 --error 0.25 --threads 6 --level balanced --enc 5 --dec 5 --save air.gfz
out/native/gridfurl verify air.gfz air.f32 --threads 6
node tools/bench_web.mjs air.gfz out/web air.f32
```

The optional comparison uses a separately built SPERR with OpenMP. Point CMake at the directory containing `SPERR_C_API.h` and the matching library, using paths your linker can read. Neither is required by the main project.

```sh
cmake -S . -B out/compare -G Ninja -DCMAKE_BUILD_TYPE=Release -DGRIDFURL_COMPARE_SPERR=ON -DSPERR_INCLUDE_DIR=/path/to/SPERR/include -DSPERR_LIBRARY=/path/to/libSPERR.a
cmake --build out/compare --target compare_sperr
out/compare/compare_sperr air.f32 721x1440x504 0.25 0.15 6 5
```

The executable prints a CSV with round zero for warm-up. This experiment used `OMP_DYNAMIC=FALSE` and `OMP_WAIT_POLICY=PASSIVE`. Avoid simultaneous benchmark jobs. The C ABI and command-line readers work without access to any prior code or dataset.
