#!/usr/bin/env python3
"""Memory barriers of the title for processors with ARM64.

The title was written for a processor that may show the memory writes of one thread to another thread in a different
order, so it has barrier instructions (sync, lwsync, eieio) wherever that matters, for example before it releases a lock.
rexglue leaves them out: "x86 has strong ordering so this is a no-op". ARM64 has no such order. Without the barriers a
thread could take a lock and still see old data behind it, rarely and at random.

This script writes copies of the generated files with the barriers put back, and barriers.cmake with their names for
native_renderer.cmake. It takes the files of guest_code/drawing_code.py where there are any. All of it is translated game
code and must not be shared.

    python tools/native_renderer/arm64/guest_barriers.py PROJECT_FOLDER
"""
from pathlib import Path
import re
import sys

BARRIER = re.compile(r"^(\t+)// (sync|lwsync|eieio)[ \t]*$", re.M)  # rexglue writes every instruction as a comment
FENCE = {"sync": "seq_cst", "lwsync": "acq_rel", "eieio": "acq_rel"}


def names_in(path: Path) -> list:
    if not path.is_file():
        return []
    return re.findall(r"\b(\w+\.\d+\.cpp|\w+\.cpp)\b", path.read_text(encoding="utf-8").split("set(", 1)[-1])


def update(path: Path, text: str):
    """Only when something changed, so that a build does not compile it again."""
    data = text.encode("utf-8")
    if not path.is_file() or path.read_bytes() != data:
        path.write_bytes(data)


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    generated = Path(sys.argv[1]) / "generated"
    drawing = generated / "drawing"
    changed = set(names_in(drawing / "drawing_code.cmake"))
    out = generated / "arm64"
    out.mkdir(exist_ok=True)
    names, count = [], 0
    for path in sorted((generated / "default").glob("*.cpp")):
        source = drawing / path.name if path.name in changed else path
        text = source.read_bytes().decode("utf-8")
        text, n = BARRIER.subn(lambda m: f"{m[0]}\n{m[1]}std::atomic_thread_fence(std::memory_order_{FENCE[m[2]]});", text)
        if n:
            update(out / path.name, text)
            names.append(path.name)
            count += n
    if not count:
        print(f"ARM64_BARRIERS FAIL no barrier instruction found in {generated / 'default'}")
        return 1
    for path in out.glob("*.cpp"):
        if path.name not in names:
            path.unlink()
    update(out / "barriers.cmake", "# Written by tools/native_renderer/arm64/guest_barriers.py\n"
           "set(R3HD_BARRIER_FILES\n  " + "\n  ".join(names) + ")\n")
    print(f"ARM64_BARRIERS OK {count} barriers in {len(names)} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
