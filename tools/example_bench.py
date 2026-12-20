"""Run small, public synthetic cases without downloading any datasets.

Usage: python tools/example_bench.py out/native/gridfurl_bench --threads 6
Requires NumPy. Temporary arrays are removed when the command exits.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import numpy as np


def fields():
    # Data is generated in integer coordinates for reproducibility.
    t = np.arange(131071, dtype=np.int32)
    ramp = np.abs(t % 1024 - 512)
    yield "triangle", (ramp / 17).astype("<f4"), 0.01
    y, x = np.ogrid[-384:385, -640:641]
    hills = (65000 - 5*y*y + 2*x*y + 9*x*x) / (900 + (x*x + 4*y*y)/37)
    yield "surface", hills.astype("<f4"), 0.1

    # 3-D field with a short cycle and fixed-point measurements.
    y, x, k = np.ogrid[:97, :193, :120]
    measured = 6*x - 4*y + np.abs((k - x//4 + y//7) % 24 - 12) * 3
    a = measured.astype("<f4") / np.float32(20)
    yield "measurements", a, 0.25
    yield "measurements", a, 0

    # Some missing locations and some entire rows of blanks.
    a[(x[..., 0] + y[..., 0]) % 19 == 0] = np.nan
    a[:16] = 0
    yield "sparse", a, 0.25

    # Uniform random bits, replacing nonfinite exponents with finite ones.
    # Little redundancy remains in exact mode. The raw fallback is intentional.
    bits = np.random.Generator(np.random.PCG64(76453)).integers(
        0, 1 << 32, size=(1024, 1024), dtype="<u4")
    bits[(bits & 0x7f800000) == 0x7f800000] ^= 0x00800000
    yield "random_words", bits.view("<f4"), 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bench", type=Path)
    parser.add_argument("--threads", type=int, default=6)
    args = parser.parse_args()
    rows = []
    with tempfile.TemporaryDirectory() as folder:
        raw = Path(folder) / "example.f32"
        for name, a, eps in fields():
            a.tofile(raw)
            for level in ("fast", "balanced", "compact"):
                cmd = [str(args.bench.resolve()), str(raw), "--shape", "x".join(map(str, a.shape)),
                       "--error", str(eps), "--threads", str(args.threads), "--level", level]
                b = json.loads(subprocess.check_output(cmd))
                if not b["verified"] or b["values"] != a.size or b["max_abs"] > eps:
                    raise RuntimeError(f"validation failure in {name}, {level}")
                b.update(case=name, source_sha256=hashlib.sha256(a.tobytes()).hexdigest())
                rows.append(b)
    print(json.dumps(dict(numpy=np.__version__, cases=rows), indent=2))


if __name__ == "__main__":
    main()
