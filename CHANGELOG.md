# Changelog

GridFurl releases have a software version and a separate GFZ file format version. During the 0.x series, interfaces and the experimental format may change. Keep the source data needed to regenerate an archive.

## [0.1.0] - 2026-12-20

First public release, using GFZ v1.

- Encode one-, two- and three-dimensional Float32 arrays. Use a pointwise absolute error limit or bit-exact mode, including signed zeros and NaN payloads.
- Choose `fast`, `balanced` or `compact` within one file format. Decode an entire array or individual indexed tiles with integrity checks.
- Use a C API, a command-line tool, NumPy bindings or a browser decoder with local file and HTTP range readers.
- Explore a synthetic temperature field in an offline viewer with English and Simplified Chinese controls.
- Inspect the [format specification](docs/format.md), [test vectors](tests/vectors.json) and [measurement methods and results](docs/benchmarks.md).

The encoder needs the source and working data in memory. A GFZ file stores numeric samples and their shape. Keep axis coordinates, units and provenance separately.

[0.1.0]: https://github.com/lisiqi1983/GridFurl/releases/tag/v0.1.0
