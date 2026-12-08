"""Build uncompressed sRGB DDS cubes from the original sky panoramas."""
from pathlib import Path
import struct

import cv2
import numpy as np


ROOT = Path(__file__).resolve().parents[1] / "src" / "launcher" / "skies"
SIZE = 512


def prepare_panorama(path):
    pixels = cv2.cvtColor(cv2.imread(str(path)), cv2.COLOR_BGR2RGB).astype(np.float32)
    height, width = pixels.shape[:2]
    band = width // 14
    # Blend only the longitudinal join. Both sides approach the same value at the seam.
    ramp = (0.5 * (1 + np.cos(np.linspace(0, np.pi, band)))).reshape(1, -1, 1)
    left, right = pixels[:, :band].copy(), pixels[:, -band:][:, ::-1].copy()
    midpoint = (left + right) * 0.5
    pixels[:, :band] = left + (midpoint - left) * ramp
    pixels[:, -band:] = (right + (midpoint - right) * ramp)[:, ::-1]
    for cap in (pixels, pixels[::-1]):
        count = max(2, height // 30)
        blend = np.linspace(1, 0, count).reshape(-1, 1, 1) ** 2
        cap[:count] += (cap[0].mean(axis=0) - cap[:count]) * blend
    return pixels


def face_directions(face, size):
    edge = np.linspace(-1, 1, size) if size > 1 else np.array([0.0])
    s, t = np.meshgrid(edge, edge)
    one = np.ones_like(s)
    axes = ((one, -t, -s), (-one, -t, s), (s, one, t),
            (s, -one, -t), (s, -t, one), (-s, -t, -one))
    directions = np.stack(axes[face], axis=-1)
    return directions / np.linalg.norm(directions, axis=2, keepdims=True)


def build(source):
    panorama = prepare_panorama(source)
    height, width = panorama.shape[:2]
    mips = SIZE.bit_length()
    layers = [[] for _ in range(6)]
    worst = 0
    for mip in range(mips):
        size = SIZE >> mip
        # Filtering the panorama first shares the footprint across all six faces.
        pw, ph = max(8, size * 4), max(4, size * 2)
        filtered = cv2.resize(panorama, (pw, ph), interpolation=cv2.INTER_AREA)
        borders = {}
        for face in range(6):
            vectors = face_directions(face, size)
            longitude = np.arctan2(vectors[:, :, 1], vectors[:, :, 0])
            u = np.mod(longitude / (2 * np.pi) + 0.5, 1.0) * (pw - 1)
            v = np.arccos(np.clip(-vectors[:, :, 2], -1, 1)) / np.pi * (ph - 1)
            rgb = cv2.remap(filtered, u.astype(np.float32), v.astype(np.float32),
                            cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
            if size == 1:
                rgb[:] = cv2.mean(panorama)[:3]
            rgb = np.rint(rgb).clip(0, 255).astype(np.uint8)
            if size > 1:
                boundary = np.zeros((size, size), dtype=bool)
                boundary[[0, -1], :] = True
                boundary[:, [0, -1]] = True
                for direction, color in zip(vectors[boundary], rgb[boundary]):
                    key = tuple(np.rint(direction * 1_000_000).astype(int))
                    previous = borders.setdefault(key, color)
                    worst = max(worst, int(np.abs(previous.astype(int) - color).max()))
            alpha = np.full((size, size, 1), 255, np.uint8)
            layers[face].append(np.concatenate((rgb, alpha), axis=2).tobytes())
    if worst > 1:
        raise ValueError(f"{source.name} has a {worst}-level discontinuity at a cube edge")
    # DX10 texture cube, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB. The game loads its own
    # ordinary environment cubes as complete DDS files, without a split streaming header.
    header = [124, 0x2100F, SIZE, SIZE, SIZE * 4, 0, mips, *([0] * 11),
              32, 4, int.from_bytes(b"DX10", "little"), 0, 0, 0, 0, 0,
              0x401008, 0xFE00, 0, 0, 0]
    target = ROOT / "textures" / (source.stem + ".dds")
    target.parent.mkdir(exist_ok=True)
    with target.open("wb") as output:
        output.write(b"DDS " + struct.pack("<31I", *header) + struct.pack("<5I", 29, 3, 4, 1, 0))
        for layer in layers:
            output.writelines(layer)
    print(f"{target.name}: {mips} mip levels, {worst}/255 maximum edge difference", flush=True)


if __name__ == "__main__":
    for asset in sorted((ROOT / "art").glob("*.png")):
        build(asset)
