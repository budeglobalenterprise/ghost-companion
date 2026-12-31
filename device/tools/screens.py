"""Pictures for README.md from build/faces.ppm, which update.cmd --check draws with the firmware's own code."""
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
W, H, GAP = 320, 240, 12
# Cells of the sheet in the order of test/preview.cpp: columns, then which ones.
SHEETS = {"ghost.png": (4, [0, 1, 7, 8, 9, 10, 12, 13]),
          "pages.png": (3, [20, 35, 15, 19, 22, 24, 25, 26, 27, 28, 29, 30]),
          "after-hours.png": (2, [36, 37]),
          "mentor.png": (3, [35, 36, 38, 39, 40, 41])}


def png(path, width, rows):
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, len(rows), 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(b"".join(b"\0" + r for r in rows), 9)) + chunk(b"IEND", b""))


raw = (ROOT / "build/faces.ppm").read_bytes()
_, across, down, _ = raw[:raw.index(b"\n")].split()
pixels, line = raw[raw.index(b"\n") + 1:], int(across) * 3
assert int(across) == 4 * W and len(pixels) == line * int(down)

(ROOT / "assets").mkdir(exist_ok=True)
for name, (cols, cells) in SHEETS.items():
    width = cols * (W + GAP) + GAP
    rows = [b"\xff" * width * 3] * GAP
    for at in range(0, len(cells), cols):
        for y in range(H):
            row = b"\xff" * GAP * 3
            for c in cells[at:at + cols]:
                start = (c // 4 * H + y) * line + c % 4 * W * 3
                row += pixels[start:start + W * 3] + b"\xff" * GAP * 3
            rows.append(row.ljust(width * 3, b"\xff"))
        rows += [b"\xff" * width * 3] * GAP
    png(ROOT / "assets" / name, width, rows)
