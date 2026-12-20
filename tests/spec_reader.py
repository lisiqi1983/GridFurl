"""Executable reading notes for the v1 specification.

This slow, independent oracle is for small trusted fixtures only. It uses
ordinary Python integers and no GridFurl code. The production bindings in
python/ use the checked native implementation.
"""
from base64 import b64decode
from hashlib import sha256
from itertools import product
import json
from math import prod, sin, trunc
from pathlib import Path
from struct import pack, unpack
import subprocess
import sys
from tempfile import TemporaryDirectory


def check(ok):
    if not ok:
        raise AssertionError("invalid reference fixture")


def crc(data):
    c = 0xffffffff
    for byte in data:
        c ^= byte
        for _ in range(8):
            c = (c >> 1) ^ (0x82f63b78 if c & 1 else 0)
    return c ^ 0xffffffff


class Cursor:
    def __init__(self, data):
        self.data = data
        self.i = 0

    def take(self, n):
        pos = self.i
        self.i += n
        check(self.i <= len(self.data))
        return self.data[pos:self.i]

    def word(self, size):
        return int.from_bytes(self.take(size), "little")

    def var(self):
        v = 0
        for k in (0, 7, 14):
            b = self.word(1)
            v += (b & 127) << k
            if b < 128:
                check(k == 0 or b != 0)
                return v
        raise ValueError("oversized varint")

    def left(self):
        return len(self.data) - self.i


def table(r):
    lut = [None] * 2048
    symbol = base = 0
    while base < 2048:
        symbol += r.var()
        f = r.var()
        check(symbol < 378 and 0 < f <= 2048 - base)
        for i in range(f):
            x = f + i
            k = 12 - x.bit_length()
            lut[(base+i)*1283 % 2048] = (symbol, k, (x << k)-2048)
        base += f
        symbol += 1
    return lut


def wrap(x):
    return (x + 32768) % 65536 - 32768


def bands(r, shape, exact):
    strides = [1 << max(0, d-2).bit_length() for d in shape]
    known = [sorted({0, d-1}) for d in shape]
    records = []
    while len(records) < 2 if exact else not records or max(strides) > 1:
        a, b = r.take(2)
        axis = a >> 6
        gain = 1 + (a & 31)
        points = known.copy()
        width = 0
        if exact:
            check(axis == 3 and gain == 1)
            points = [range(d) for d in shape]
        elif records:
            check(axis < 3 and strides[axis] > 1)
            strides[axis] //= 2
            width = strides[axis]
            points[axis] = list(range(width, shape[axis]-1, 2*width))
            known[axis] = sorted(points[axis] + known[axis])
        else:
            check(axis == 3)
        count = prod(map(len, points))
        key = (b >> 6) + (4*(r.var()+1) if a & 32 else 0)
        check(key <= count)
        events = key-1 if key else count
        records.append((axis, gain, width, points, b & 15, (b >> 4) & 3, events))
    return records


def coefficients(r, records, models):
    low, high = unpack("<HH", r.take(4))
    states = [low % 2048, high]
    pos = low >> 11
    bits = r.take(r.left())
    check(pos < 8 and high < 2048 and (not pos or not bits[0] % (1 << pos)))

    def read(k):
        nonlocal pos
        off = pos // 8
        word = int.from_bytes(bits[off:off+4], "little")
        result = (word >> (pos % 8)) % (1 << k)
        pos += k
        check(pos <= len(bits)*8)
        return result

    for axis, gain, width, points, model, filter_id, events in records:
        y, x, t = map(len, points)
        q = [0] * (y*x*t)
        at = ctx = sign = 0
        for j in range(events):
            lane = j % 2
            sym, k, base = models[model][ctx][states[lane]]
            states[lane] = base + read(k)
            g, v = divmod(sym, 21)
            gap = g if g < 4 else (1 << (g-2)) + read(g-2)
            z = v if v < 8 else (1 << (v-5)) + read(v-5)
            ctx = int(gap+z >= 2) if z < 2 else (2 if z < 6 else 3)
            sign ^= z & 1
            at += gap
            q[at] = wrap((1 + z//2) * (-1 if sign else 1))
            at += 1
        lag = (0, 1, t, x*t)[filter_id]
        if lag:
            for i in range(lag, len(q)):
                q[i] = wrap(q[i] + q[i-lag])
        yield axis, gain, width, points, q
    check(pos == 8*len(bits) and states == [0, 0])


def tile(payload, shape, models):
    n = prod(shape)
    if not payload:
        return bytes(n*4)
    r = Cursor(payload)
    tag = r.word(1)
    if tag == 0:
        return r.take(n*4)
    if tag == 1:
        return r.take(4)*n
    check(tag in (2, 3, 6, 10, 14))
    exact = tag == 3
    if not exact:
        bias, unit = unpack("<ff", r.take(8))
    patches = Cursor(r.take(r.var()) if tag & 4 else b"")
    seq = coefficients(r, bands(r, shape, exact), models)
    if exact:
        (_, _, _, _, lo), (_, _, _, _, hi) = seq
        return b"".join(pack("<hh", a, b) for a, b in zip(lo, hi))
    grid = {}
    for axis, gain, width, points, coeff in seq:
        for point, q in zip(product(*points), coeff):
            predicted = 0
            if axis != 3:
                i = point[axis]
                end = shape[axis]-1

                def neighbor(d):
                    p = list(point)
                    p[axis] = min(end, i+d*width)
                    return grid[tuple(p)]

                a, b = neighbor(-1), neighbor(1)
                if i+width > end:
                    predicted = a + trunc((b-a)*width / (width+end-i))
                elif 3*width <= i <= end-3*width:
                    predicted = round((9*(a+b)-neighbor(-3)-neighbor(3))/16)
                else:
                    predicted = round((a+b)/2)
            grid[point] = wrap(predicted + gain*q)
    result = bytearray()
    for pos in product(*map(range, shape)):
        if tag & 8:
            numerator, = unpack("<f", pack("<f", bias + grid[pos]))
            result.extend(pack("<f", numerator / unit))
        else:
            sample, = unpack("<f", pack("<f", grid[pos]*unit))
            result.extend(pack("<f", bias + sample))
    end = 0
    word = bytes(4)
    while patches.left():
        key = patches.var()
        start = end + (key >> 2)
        count = 1 + (patches.var() if key & 1 else 0)
        if key & 2:
            word = patches.take(4)
        end = start + count
        check(end <= n)
        result[start*4:end*4] = word*count
    return bytes(result)

def decode(data):
    r = Cursor(data)
    check(r.take(9) == b"GridFurl\x01")
    rank, count, reserved = r.take(3)
    check(0 < rank <= 3 and count <= 16 and reserved == 0)
    shape = unpack("<III", r.take(12))
    sides = [x+1 for x in r.take(3)]
    check(r.word(1) == 0)
    r.take(4)
    n, index, size = unpack("<IIQ", r.take(16))
    check(r.word(8) == 0 and size == len(data))
    check(r.word(4) == crc(data[64:index]) and r.word(4) == crc(data[:60]))
    check(n == prod((m+s-1)//s for m, s in zip(shape, sides)))
    bases = [r.word(8) for _ in range((n+255)//256)]
    entries = [unpack("<II", r.take(8)) for _ in range(n)]
    models = [[table(r) for _ in range(4)] for _ in range(count)]
    check(r.i == index)
    out = bytearray(4*prod(shape))
    for i, origin in enumerate(product(*(range(0, m, s) for m, s in zip(shape, sides)))):
        sy, sx, st = origin
        dims = tuple(min(m-o, s) for m, o, s in zip(shape, origin, sides))
        dy, dx, dt = dims
        end, expected = entries[i]
        payload = r.take(bases[i//256] + end - r.i)
        check(crc(payload) == expected)
        block = tile(payload, dims, models)
        for y in range(dy):
            for x in range(dx):
                start = ((sy+y)*shape[1]*shape[2] + (sx+x)*shape[2] + st)*4
                local = (y*dx+x)*dt*4
                out[start:start+4*dt] = block[local:local+4*dt]
    check(not r.left())
    return out


def main():
    check(crc(b"123456789") == 0xe3069283)
    for case in json.loads(Path(__file__).with_name("vectors.json").read_text(encoding="utf-8")):
        result = decode(b64decode(case["gfz_base64"]))
        check(sha256(result).hexdigest() == case["decoded_sha256"])
    cli = Path(sys.argv[1]).resolve()
    with TemporaryDirectory(prefix="gf-spec-") as tmp:
        for i, (dims, block, error, level) in enumerate([
            ((11, 37, 71), (9, 23, 51), ".17", "balanced"),
            ((17, 33, 112), (17, 33, 112), ".25", "compact"),
            ((33, 180), (3, 5), "0", "fast"),
            ((35, 175), (35, 175), "0", "balanced"),
            ((2333,), (99,), ".3", "fast"),
            ((19, 21, 37), (17, 12, 25), "0", "compact"),
        ]):
            raw = Path(tmp)/f"{i}.raw"
            archive = Path(tmp)/f"{i}.gfz"
            expected = Path(tmp)/f"{i}.out"
            a = bytearray()
            for j in range(prod(dims)):
                if j % 983 < 7:
                    a.extend(pack("<I", 0xffc20001))
                else:
                    a.extend(pack("<f", (52000+j%919)/20 if i == 5 else round(4*sin(.013*j)+sin(.7*j), 3)))
            raw.write_bytes(a)
            subprocess.run([cli, "pack", raw, archive, "--shape", "x".join(map(str, dims)),
                            "--tile", "x".join(map(str, block)), "--level", level,
                            "--error", error], check=True, stdout=subprocess.DEVNULL)
            subprocess.run([cli, "unpack", archive, expected], check=True)
            check(decode(archive.read_bytes()) == expected.read_bytes())
    print("Independent spec reader matched 8 fixtures and 6 generated archives.")


if __name__ == "__main__":
    main()
