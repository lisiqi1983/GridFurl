"""Thin NumPy binding to the public GridFurl C ABI.

Build the shared library, then place it next to this module or set
GRIDFURL_LIBRARY. Input is already Float32 so the error bound applies
to exactly the values supplied by the caller.
"""
import ctypes as ct
import math
import itertools
import operator
import os
from pathlib import Path
import sys
import weakref

import numpy as np

_U = ct.c_uint32
_Size = ct.c_size_t
_P = ct.c_void_p
_Triple = _U * 3
_COMMON = [("rank", _U), ("shape", _Triple), ("tile", _Triple), ("max_error", ct.c_float)]


class _Options(ct.Structure):
    _fields_ = _COMMON + [("level", _U), ("threads", _U)]


class _Info(ct.Structure):
    _fields_ = _COMMON + [("tiles", _U), ("index_bytes", _U),
                          ("file_bytes", ct.c_uint64), ("values", ct.c_uint64)]


class _Tile(ct.Structure):
    _fields_ = [("origin", _Triple), ("shape", _Triple), ("offset", ct.c_uint64),
                ("bytes", _U), ("values", _U)]


def _load():
    here = Path(__file__).resolve().parent
    name = ("libgridfurl.dll" if os.name == "nt" else
            "libgridfurl.dylib" if sys.platform == "darwin" else "libgridfurl.so")
    path = os.environ.get("GRIDFURL_LIBRARY")
    if not path:
        path = next((str(p) for p in (here / name, here.parent / "out/shared" / name) if p.is_file()), None)
    if not path:
        raise ImportError("Build the GridFurl shared library and set GRIDFURL_LIBRARY.")
    lib = ct.CDLL(str(Path(path).resolve()))

    def bind(symbol, result, *args):
        fn = getattr(lib, "gf_" + symbol)
        fn.argtypes, fn.restype = list(args), result

    bind("message", ct.c_char_p, ct.c_int)
    bind("encode", ct.c_int, _P, _Size, ct.POINTER(_Options), ct.POINTER(_P))
    bind("buffer_data", _P, _P)
    bind("buffer_size", _Size, _P)
    bind("buffer_free", None, _P)
    bind("get_info", ct.c_int, _P, _Size, ct.POINTER(_Info))
    bind("decode", ct.c_int, _P, _Size, _P, _Size, _U)
    bind("open", ct.c_int, _P, _Size, ct.POINTER(_P))
    bind("locate", ct.c_int, _P, _U, ct.POINTER(_Tile))
    bind("decode_tile", ct.c_int, _P, _U, _P, _Size, _P, _Size)
    bind("close", None, _P)
    return lib


_lib = _load()


def _check(rc):
    if rc:
        message = _lib.gf_message(rc).decode("ascii")
        if rc == 4:
            raise MemoryError(message)
        raise ValueError(message)


def _threads(n):
    if not isinstance(n, int) or not 1 <= n <= 256:
        raise ValueError("threads must be in 1..256")
    return n


def _triple(values, rank):
    if len(values) != rank or not all(isinstance(n, (int, np.integer)) and 0 < n < 2**32 for n in values):
        raise ValueError("invalid dimensions")
    return _Triple(*([1] * (3 - rank) + list(map(int, values))))


def encode(array, max_error, *, level="balanced", tile=None, threads=1):
    """Compress a nonempty 1-D, 2-D or 3-D Float32 array. Zero requests exact bits."""
    a = np.asarray(array)
    if a.dtype != np.dtype("<f4"):
        raise TypeError("expected little-endian float32")
    if not 1 <= a.ndim <= 3:
        raise ValueError("expected 1 to 3 dimensions")
    a = np.require(a, requirements=['C', 'A'])
    if not math.isfinite(max_error) or not 0 <= max_error <= float(np.finfo(np.float32).max):
        raise ValueError("invalid error bound")
    eps = np.float32(max_error)
    if float(eps) > max_error:
        eps = np.nextafter(eps, np.float32(0))
    if eps == 0 and max_error != 0:
        raise ValueError("error bound too small")
    block = _Triple() if tile is None else _triple(tile, a.ndim)
    options = _Options(a.ndim, _triple(a.shape, a.ndim), block, eps,
                       ("fast", "balanced", "compact").index(level), _threads(threads))
    result = _P()
    _check(_lib.gf_encode(a.ctypes.data, a.size, ct.byref(options), ct.byref(result)))
    try:
        return ct.string_at(_lib.gf_buffer_data(result), _lib.gf_buffer_size(result))
    finally:
        _lib.gf_buffer_free(result)


def info(blob):
    """Read metadata from at least the 64-byte fixed header."""
    data = memoryview(blob).cast("B")[:64].tobytes()
    meta = _Info()
    _check(_lib.gf_get_info(data, len(data), ct.byref(meta)))
    return dict(shape=tuple(meta.shape)[-meta.rank:], tile=tuple(meta.tile)[-meta.rank:],
                max_error=meta.max_error, tiles=meta.tiles, index_bytes=meta.index_bytes,
                file_bytes=meta.file_bytes, values=meta.values)


def decode(blob, *, threads=1, max_bytes=2**31):
    """Return a C-contiguous Float32 array. Set max_bytes for larger trusted inputs."""
    meta = info(blob)
    b = np.frombuffer(blob, dtype=np.uint8)
    if b.nbytes != meta["file_bytes"]:
        raise ValueError("archive length mismatch")
    if 4 * meta["values"] > max_bytes:
        raise ValueError("grid exceeds output limit")
    output = np.empty(meta["shape"], dtype="<f4")
    _check(_lib.gf_decode(b.ctypes.data, b.size, output.ctypes.data, output.size, _threads(threads)))
    return output


class Reader:
    """Read single tiles from a seekable file. Use as a context manager, one per thread."""
    def __init__(self, path, *, max_index_bytes=64*1024**2, max_bytes=2**31):
        self.max_bytes = max_bytes
        self._reader = _P()
        self._file = Path(path).open("rb")
        self._finalize = weakref.finalize(self, _lib.gf_close, self._reader)
        try:
            self.info = info(self._file.read(64))
            if self.info["file_bytes"] != os.fstat(self._file.fileno()).st_size:
                raise ValueError("archive length mismatch")
            if self.info["index_bytes"] > max_index_bytes:
                raise ValueError("index exceeds limit")
            self._file.seek(0)
            prefix = self._file.read(self.info["index_bytes"])
            _check(_lib.gf_open(prefix, len(prefix), ct.byref(self._reader)))
        except BaseException:
            self.close()
            raise

    def _locate(self, index):
        if not self._reader.value:
            raise ValueError("closed reader")
        if not isinstance(index, int) or not 0 <= index < self.info["tiles"]:
            raise IndexError(index)
        part = _Tile()
        _check(_lib.gf_locate(self._reader, index, ct.byref(part)))
        return part

    def locate(self, index):
        part = self._locate(index)
        rank = len(self.info["shape"])
        return dict(shape=tuple(part.shape)[-rank:], origin=tuple(part.origin)[-rank:],
                    offset=part.offset, bytes=part.bytes)

    def tile(self, index):
        part = self.locate(index)
        self._file.seek(part["offset"])
        blob = self._file.read(part["bytes"])
        output = np.empty(part["shape"], dtype="<f4")
        _check(_lib.gf_decode_tile(self._reader, index, blob, len(blob), output.ctypes.data, output.size))
        return output

    def __getitem__(self, item):
        """Read only overlapping tiles. Supports integers, ellipsis and unit-step slices."""
        if not self._reader.value:
            raise ValueError("closed reader")
        shape = self.info["shape"]
        tile = self.info["tile"]
        rank = len(shape)
        key = item if isinstance(item, tuple) else (item,)
        ellipsis = [i for i, k in enumerate(key) if k is Ellipsis]
        if len(ellipsis) > 1 or len(key) - len(ellipsis) > rank:
            raise IndexError("invalid index")
        if ellipsis:
            i = ellipsis[0]
            key = key[:i] + (slice(None),) * (rank - len(key) + 1) + key[i+1:]
        key += (slice(None),) * (rank - len(key))
        start, stop, final = [], [], []
        for k, dim in zip(key, shape):
            if isinstance(k, slice):
                a, b, step = k.indices(dim)
                if step != 1:
                    raise ValueError("only unit slice steps are supported")
                b = max(a, b)
                final.append(slice(None))
            else:
                if isinstance(k, (bool, np.bool_)):
                    raise IndexError("boolean indexing is unsupported")
                a = operator.index(k)
                if a < 0:
                    a += dim
                if not 0 <= a < dim:
                    raise IndexError(k)
                b = a + 1
                final.append(0)
            start.append(a)
            stop.append(b)
        extent = tuple(b - a for a, b in zip(start, stop))
        if 4 * math.prod(extent) > self.max_bytes:
            raise ValueError("window exceeds output limit")
        out = np.empty(extent, dtype="<f4")
        if out.size:
            counts = tuple((d+t-1)//t for d, t in zip(shape, tile))
            spans = [range(a//t, (b-1)//t + 1) for a, b, t in zip(start, stop, tile)]
            for coord in itertools.product(*spans):
                number = 0
                src, dst = [], []
                for i, count, t, a, b in zip(coord, counts, tile, start, stop):
                    number = number * count + i
                    base = i * t
                    left, right = max(a, base), min(b, base+t)
                    src.append(slice(left-base, right-base))
                    dst.append(slice(left-a, right-a))
                out[tuple(dst)] = self.tile(number)[tuple(src)]
        return out[tuple(final)]

    def close(self):
        if self._reader.value:
            self._finalize()
            self._reader = _P()
        self._file.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()
