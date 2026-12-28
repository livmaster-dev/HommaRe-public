# native-screens/art/slate_grain.py - the seamless grain tile of the menus'
# gray slate, the panels' middle (slate-grain-256.png; Slate in
# native-screens/android/.../Theme.kt, SlateFill in GameKit.swift), our own:
# no game data in it.
# RGBA: light specks (white, low alpha) and dark mottling (black, low alpha),
# blended with plain alpha over a gradient, so any canvas can draw it.
#   python3 -I slate_grain.py slate-grain-256.png 256   (seeded: the same bytes)
import math, random, struct, sys, zlib

N = int(sys.argv[2]) if len(sys.argv) > 2 else 256
out = sys.argv[1]
random.seed(5)

def lattice(cells):
    return [[random.random() for _ in range(cells)] for _ in range(cells)]

def value_noise(grid, cells, x, y):
    # periodic in N: wraps at the tile edge
    fx = x / N * cells; fy = y / N * cells
    x0 = int(fx) % cells; y0 = int(fy) % cells
    x1 = (x0 + 1) % cells; y1 = (y0 + 1) % cells
    tx = fx - int(fx); ty = fy - int(fy)
    sx = tx * tx * (3 - 2 * tx); sy = ty * ty * (3 - 2 * ty)
    a = grid[y0][x0] + (grid[y0][x1] - grid[y0][x0]) * sx
    b = grid[y1][x0] + (grid[y1][x1] - grid[y1][x0]) * sx
    return a + (b - a) * sy

octaves = [(4, 0.45), (8, 0.28), (16, 0.17), (32, 0.10)]
grids = [(lattice(c), c, w) for c, w in octaves]

rows = []
for y in range(N):
    row = bytearray([0])
    for x in range(N):
        v = sum(value_noise(g, c, x, y) * w for g, c, w in grids)  # 0..1, ~0.5
        m = (v - 0.5) * 2.0                                          # -1..1 mottling
        g = random.random() - 0.5                                    # fine grain
        s = m * 0.75 + g * 0.5
        if s >= 0:
            a = min(255, int(s * 34))      # up to ~13% white
            row += bytes([255, 255, 255, a])
        else:
            a = min(255, int(-s * 52))     # up to ~20% black
            row += bytes([0, 0, 0, a])
    rows.append(bytes(row))

raw = b"".join(rows)
def chunk(t, d):
    c = struct.pack(">I", len(d)) + t + d
    return c + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", N, N, 8, 6, 0, 0, 0)) \
    + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
open(out, "wb").write(png)
print(out, len(png))
