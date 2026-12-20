"""Run this file after building the shared library."""
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'python'))
import gridfurl as gf  # noqa: E402


class TestGridFurl(unittest.TestCase):
    def test_types_and_limits(self):
        for dtype in (np.float64, np.int32, ">f4"):
            with self.assertRaises(TypeError):
                gf.encode(np.arange(10, dtype=dtype), 0)
        data = np.zeros((3, 5), np.float32)
        for a in (np.zeros((2, 4, 1, 1), 'f'), np.zeros(0, 'f'), np.float32(0)):
            with self.assertRaises(ValueError):
                gf.encode(a, 0)
        for eps in (-0.1, np.inf, np.nan, 1e-90):
            with self.assertRaises(ValueError):
                gf.encode(data, eps)
        for opt in (dict(threads=257), dict(threads=0), dict(tile=(0, 1)),
                    dict(tile=(257, 1)), dict(tile=(2,)), dict(level="invalid")):
            with self.assertRaises(ValueError):
                gf.encode(data, 1, **opt)
        blob = gf.encode(data, 0.1)
        self.assertLessEqual(gf.info(blob)["max_error"], 0.1)
        with self.assertRaises(ValueError):
            gf.decode(blob, max_bytes=data.nbytes-1)
        for b in (b'', blob[:-1], blob+b'\0', bytes(64)+blob[64:], blob[:-1]+b'\1'):
            with self.assertRaises(ValueError):
                gf.decode(b)

    def test_window(self):
        data = np.arange(37*33*21, dtype='f').reshape(37, 33, 21)
        with TemporaryDirectory() as folder:
            p = Path(folder) / "region.gfz"
            for a in (data[:, 0, 0], data[:, :, 0], data):
                block = gf.encode(a, 0, tile=(11, 13, 5)[:a.ndim])
                p.write_bytes(block)
                with gf.Reader(p) as r:
                    for key in (0, -1, slice(-7, -2), slice(6, 2),
                                (Ellipsis, slice(1, 16)), (Ellipsis, -1), Ellipsis):
                        np.testing.assert_array_equal(a[key], r[key])
                    with self.assertRaises(IndexError):
                        _ = r[1000]
                    with self.assertRaises(ValueError):
                        _ = r[::2]
                    with self.assertRaises(IndexError):
                        _ = r[..., ...]
                    if a.ndim == 3:
                        np.testing.assert_array_equal(a[3:30, -3, 1:18], r[3:30, -3, 1:18])
                        np.testing.assert_array_equal(a[3, 8, :], r[3, 8, :])
                        self.assertEqual(a[-1, -2, 0], r[-1, -2, 0])
                with gf.Reader(p, max_bytes=4) as r:
                    with self.assertRaises(ValueError):
                        _ = r[:]
                # A corrupted last tile must not be read by the first query.
                p.write_bytes(block[:-1]+bytes([block[-1]^1]))
                with gf.Reader(p) as r:
                    np.testing.assert_array_equal(a[0], r[0])
                    with self.assertRaises(ValueError):
                        _ = r[-1]

    def test_roundtrip(self):
        rng = np.random.default_rng(47)
        raw = np.ndarray((13, 33, 97), 'f', buffer=bytearray(13*33*97*4+1), offset=1)
        raw[:] = rng.normal(size=raw.shape)
        raw.view('u4')[0, 0, :6] = [0x80000000, 0x7fa34da2, 0xffc00042, 0xff800000, 0x7f800000, 1]
        for a in (raw[0, 0], raw[0].T, raw, raw[::-1, ::2, ::-2]):
            for eps, level in ((0, 'fast'), (.2, 'fast'), (.2, 'balanced'), (.2, 'compact')):
                tile = (7, 23, 51)[-a.ndim:]
                b = gf.encode(a, eps, tile=tile, level=level, threads=3)
                self.assertEqual(b, gf.encode(a, eps, tile=tile, level=level))
                meta = gf.info(memoryview(b)[:64])
                self.assertEqual(meta["shape"], a.shape)
                self.assertEqual(meta["tile"], tile)
                self.assertEqual(meta["file_bytes"], len(b))
                d = gf.decode(b, threads=2)
                self.assertEqual(d.dtype, a.dtype)
                exact = ~np.isfinite(a) | (eps == 0)
                np.testing.assert_array_equal(a.view('u4')[exact], d.view('u4')[exact])
                self.assertTrue(np.all(np.abs(a[~exact].astype('d') - d[~exact]) <= eps))
                with TemporaryDirectory() as folder:
                    p = Path(folder) / '示例.gfz'
                    p.write_bytes(b)
                    with self.assertRaises(ValueError):
                        gf.Reader(p, max_index_bytes=64)
                    with gf.Reader(p) as reader:
                        self.assertEqual(reader.info, meta)
                        count = 0
                        for k in reversed(range(meta["tiles"])):
                            part = reader.locate(k)
                            pos = tuple(slice(v, v+n) for v, n in zip(part['origin'], part['shape']))
                            block = reader.tile(k)
                            np.testing.assert_array_equal(block.view("u4"), d[pos].view("u4"))
                            count += block.size
                        self.assertEqual(count, a.size)
                        with self.assertRaises(IndexError):
                            reader.tile(-1)
                    reader.close()
                    with self.assertRaises(ValueError):
                        reader.tile(0)


if __name__ == "__main__":
    unittest.main()
