#!/usr/bin/env python3
"""Makes the shader pack of the native renderer for Vulkan from the player's own game (see src/title_shaders.h).

The title's shaders are part of the game, so a program for other people must not contain them, not even converted. This
script runs on the player's computer: port_game_shaders.py converts them, DXC compiles them to SPIR-V, and the result goes
into the cache folder of the game home. The pack is private data like the game itself: never share it.

    python3 make_shader_pack.py GAME_FOLDER PACK_FILE [--dxc PATH] [--force]

GAME_FOLDER is the extracted game (with psm/). Nothing happens when the pack already fits the game and this version.
DXC: --dxc, the environment variable R3HD_DXC, dxc/dxc next to this script (Linux package), or `dxc` in PATH. Its
libdxcompiler.so is found next to it, in ../lib, or in ../../lib/x64 (the layout of renderbag/dxc-bin).

Format, little-endian: "R3SP", version, number of shaders, 0, 16 bytes key of the sources; then for every shader five
numbers (kind 0 = vertex, 1 = pixel, 2 = pass, 3 = the pixel shader before it without the alpha test; extra; sizes of name, microcode, SPIR-V) and the three blocks, each padded
to a multiple of 4.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import port_game_shaders as port  # noqa: E402

VERSION = 1  # kPackVersion in title_shaders.cpp
FLAGS = ["-spirv", "-fspv-target-env=vulkan1.0", "-fvk-use-dx-layout", "-Wno-ignored-attributes", f"-I{HERE}"]
KINDS = {"vs": 0, "ps": 1, "pass": 2, "solid": 3}
ENTRY = {"vs": "R3VSMain", "ps": "R3PSMain", "pass": "PSMain", "solid": "R3PSMain"}


def fail(text):
    raise SystemExit(f"NATIVE_RENDERER_PACK FAIL {text}")


def find_dxc(given):
    for path in (given, os.environ.get("R3HD_DXC"), HERE / "dxc/dxc", shutil.which("dxc")):
        if path and Path(path).is_file():
            return Path(path).resolve()
    fail("DXC (DirectX Shader Compiler) not found; use --dxc")


def key(psm):
    """Everything that the result depends on: the title's shaders, the conversion and the shared headers."""
    h = hashlib.sha256(repr((VERSION, FLAGS[:-1])).encode())
    for path in [*sorted(psm.iterdir()), Path(port.__file__), Path(__file__), *sorted((HERE / "shaders").glob("*.hlsli"))]:
        if path.is_file():
            data = path.read_bytes()
            h.update(f"{path.name}:{len(data)}:".encode() + data)
    return h.digest()[:16]


def exact(spirv):
    """Marks every sum and product of a vertex shader as NoContraction, so that the driver leaves the order and the
    rounding alone. The title draws the same triangles several times with different shaders; they meet only if every shader
    gets the same position. DXC keeps `precise` for a part of them only (see R3MulMVP)."""
    words = struct.unpack(f"<{len(spirv) // 4}I", spirv)
    done, results, first_type, i = set(), [], None, 5
    while i < len(words):
        length, op = words[i] >> 16, words[i] & 0xFFFF
        if op == 71 and words[i + 2] == 42:  # OpDecorate, NoContraction
            done.add(words[i + 1])
        elif 19 <= op <= 39 and first_type is None:  # OpType*: the decorations end here
            first_type = i
        elif op in (129, 131, 133, 142, 145, 148):  # OpFAdd, FSub, FMul, VectorTimesScalar, MatrixTimesVector, Dot
            results.append(words[i + 2])
        i += length
    marks = [w for r in results if r not in done for w in (3 << 16 | 71, r, 42)]
    words = words[:first_type] + tuple(marks) + words[first_type:]
    return struct.pack(f"<{len(words)}I", *words)


def current(pack, want):
    try:
        with open(pack, "rb") as f:
            head = f.read(32)
    except OSError:
        return False
    return len(head) == 32 and head[:8] == b"R3SP" + struct.pack("<I", VERSION) and head[16:] == want


def make(game, pack, dxc=None, force=False):
    """Returns True when the pack was written, False when it was up to date."""
    psm = next((p for p in Path(game).iterdir() if p.name.lower() == "psm" and p.is_dir()), None)
    if psm is None:
        fail(f"no psm folder in {game}")
    pack, want = Path(pack), key(psm)
    if not force and current(pack, want):
        return False
    dxc = find_dxc(dxc)
    env = dict(os.environ)
    libs = [str(d) for d in (dxc.parent, dxc.parent.parent / "lib",
                                dxc.parent.parent.parent / "lib" / dxc.parent.name) if d.is_dir()]
    env["LD_LIBRARY_PATH"] = os.pathsep.join(libs + [v for v in [env.get("LD_LIBRARY_PATH")] if v])
    with tempfile.TemporaryDirectory() as tmp:
        entries = port.convert(str(psm), tmp)

        def compile_one(i):
            kind, name, _, file, _ = entries[i]
            if file is None:
                return b""
            out = Path(tmp) / f"{i}.spv"
            stage = ["-T", "vs_6_0", "-fvk-invert-y"] if kind == "vs" else ["-T", "ps_6_0"]
            r = subprocess.run([str(dxc), *FLAGS, *stage, "-E", ENTRY[kind], "-Fo", str(out), file], env=env,
                               capture_output=True, text=True)
            if r.returncode or not out.is_file():
                fail(f"DXC: {name}: {(r.stderr or r.stdout).strip()[:2000]}")
            return exact(out.read_bytes()) if kind == "vs" else out.read_bytes()

        with ThreadPoolExecutor(max(1, os.cpu_count() or 1)) as pool:
            codes = list(pool.map(compile_one, range(len(entries))))
    pad = lambda b: b + bytes(-len(b) % 4)
    data = [b"R3SP", struct.pack("<III", VERSION, len(entries), 0), want]
    for (kind, name, ucode, _, extra), code in zip(entries, codes):
        text = name.encode("latin-1") + b"\0"
        data += [struct.pack("<5I", KINDS[kind], extra, len(text), len(ucode), len(code)), pad(text), pad(ucode), pad(code)]
    pack.parent.mkdir(parents=True, exist_ok=True)
    part = pack.with_name(pack.name + ".part")
    part.write_bytes(b"".join(data))
    os.replace(part, pack)
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("game", type=Path)
    ap.add_argument("pack", type=Path)
    ap.add_argument("--dxc")
    ap.add_argument("--force", action="store_true")
    a = ap.parse_args()
    written = make(a.game, a.pack, a.dxc, a.force)
    print(f"NATIVE_RENDERER_PACK OK {'written' if written else 'up to date'} {a.pack}")


if __name__ == "__main__":
    main()
