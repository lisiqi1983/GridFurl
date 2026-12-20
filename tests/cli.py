"""Exercise command-line I/O and metadata using only the standard library."""
import base64
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

exe = Path(sys.argv[1]).resolve()


def run(*args, success=True):
    result = subprocess.run([exe, *args], capture_output=True)
    if success != (result.returncode == 0):
        raise RuntimeError((args, result.returncode, result.stderr[:300]))
    if success and result.stdout:
        return json.loads(result.stdout)


def require(condition):
    if not condition:
        raise AssertionError("unexpected CLI result")


with TemporaryDirectory(prefix="gridfurl-") as tmp:
    root = Path(tmp)
    raw = root / "格网 01.f32"
    file = root / "测试.gfz"
    output = root / "reconstructed.f32"
    tile = root / "tile.f32"
    src = struct.pack("<289f", *(i/32.0 for i in range(289)))
    raw.write_bytes(src)
    meta = run("pack", raw, file, "--shape", "17x17", "--tile", "9x9",
               "--error", "0.1", "--threads", "2")
    require(meta == run("info", file))
    require(meta["shape"] == [17, 17] and meta["tiles"] == 4)
    require(0 < meta["max_error"] <= .1 and meta["file_bytes"] == file.stat().st_size)
    require(run("verify", file, raw, "--threads", "2")["max_abs"] <= .1)
    run("unpack", file, output)
    v = output.read_bytes()
    require(len(v) == len(src))
    crop = run("tile", file, "3", tile)
    require(crop["shape"] == [8, 8] and crop["origin"] == [9, 9])
    require(tile.read_bytes() == b"".join(v[(i*17+9)*4:(i+1)*17*4] for i in range(9, 17)))
    run("tile", file, "4", root / "never-created", success=False)
    require(not (root / "never-created").exists())
    original = file.read_bytes()
    run("unpack", file, raw, success=False)
    run("pack", raw, file, "--shape", "17x17", "--error", "0", success=False)
    require(raw.read_bytes() == src and file.read_bytes() == original)
    for opt, value in [("--error", "nan"), ("--error", "1e-9999"), ("--error", "-1"),
                       ("--shape", "17x16"), ("--shape", "0"), ("--tile", "2"),
                       ("--threads", "257"), ("--level", "wrong")]:
        run("pack", raw, root / "bad.gfz", "--shape", "17x17", "--error", "0",
            opt, value, success=False)
        require(not (root / "bad.gfz").exists())
    for data in [original[:60], original[:-1], original+b"\0", bytes(64)+original[64:],
                 original[:-1]+bytes([original[-1]^0x40])]:
        file.write_bytes(data)
        run("verify", file, raw, success=False)
    fixtures = Path(__file__).with_name("vectors.json")
    for item in json.loads(fixtures.read_text(encoding="utf-8")):
        file.write_bytes(base64.b64decode(item["gfz_base64"]))
        actual = run("info", file)
        require(actual["shape"] == item["shape"] and actual["max_error"] == item["max_error"])
        target = root / (item["name"] + "-decoded.f32")
        run("unpack", file, target)
        data = target.read_bytes()
        require(hashlib.sha256(data).hexdigest() == item["decoded_sha256"])
        require(data[:4].hex() == item["first_word_le"] and data[-4:].hex() == item["last_word_le"])
print("CLI validation, UTF-8 paths, random access, range checks and no-clobber behavior passed.")
