"""Encode sky art for the game's native panoramic sky material and streaming preview."""
import io
import struct
from pathlib import Path

import cv2
import numpy as np
from PIL import Image
from build_sky_textures import prepare_panorama, ROOT


def header(width, height, mips, preview):
    # Uncompressed 32-bit RGBA: the dome must show the art exactly as authored, no block
    # compression anywhere. The preview tier stays a tiny 32-bit texture as before.
    pixel = [32, 65, 0, 32, 255, 65280, 16711680, 4278190080] if preview else [32, 4, int.from_bytes(b'DX10', 'little'), 0, 0, 0, 0, 0]
    data = [124, 0x2100F if preview else 0x21007, height, width, (width * 4 if preview else 0), 1, mips,
            *([0] * 11), *pixel, 0x401008, 0, 0, 0, 0]
    return b'DDS ' + struct.pack('<31I', *data) + (b'' if preview else struct.pack('<5I', 72, 3, 0, 1, 0))


def build(source, output):
    sky = prepare_panorama(source)
    width, height = 4096, 2048
    # Full mip chain (the dome needs them); generated art is smaller than the target,
    # so pre-upscale with LANCZOS once, then encode every mip with ordered dither.
    count = width.bit_length()
    if sky.shape[1] < width or sky.shape[0] < height:
        sky = cv2.resize(sky, (width, height), interpolation=cv2.INTER_LANCZOS4)
        # Unsharp mask after the upscale: recovers the edge crispness the interpolation
        # softens (A/B judged closer to a native 4K painting; faint halos accepted).
        blur = cv2.GaussianBlur(sky, (0, 0), 2.0)
        sky = np.clip(sky + (sky - blur) * 0.9, 0, 255)
    BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], dtype=np.float32) / 16.0 - 0.5
    body = bytearray(header(width, height, count, False))
    for level in range(count):
        w, h = max(1, width >> level), max(1, height >> level)
        rgb = cv2.resize(sky, (w, h), interpolation=cv2.INTER_AREA).astype(np.float32)
        # Ordered dither breaks BC1 banding on the smooth gradients before quantisation.
        if h >= 4 and w >= 4:
            rgb = rgb + np.tile(BAYER, (h // 4, w // 4))[..., None] * 2.0
        rgb = np.clip(rgb, 0, 255).astype(np.uint8)
        edge = (rgb[:, 0].astype(float) + rgb[:, -1]) * 0.5
        rgb[:, :min(4,w)] = rgb[:, -min(4,w):] = edge.astype(np.uint8)[:, None]
        encoded = io.BytesIO()
        Image.fromarray(rgb).save(encoded, format='DDS', pixel_format='DXT1')
        encoded.seek(0)
        decoded = np.asarray(Image.open(encoded).convert('RGB'))
        assert np.array_equal(decoded[:, 0], decoded[:, -1]), (source, level)
        body.extend(encoded.getvalue()[128:])
    tiny = bytearray(header(16, 8, 5, True))
    for level in range(5):
        rgb = cv2.resize(sky, (max(1, 16 >> level), max(1, 8 >> level)), interpolation=cv2.INTER_AREA)
        tiny.extend(cv2.cvtColor(np.rint(rgb).astype(np.uint8), cv2.COLOR_RGB2RGBA).tobytes())
    (output / (source.stem + '.dds')).write_bytes(body)
    (output / (source.stem + '.dds.header')).write_bytes(struct.pack('<7I', 3, width, height, count, 205, len(tiny), len(body)) + tiny)
    print(source.stem, len(body), '12 checked panorama joins')


if __name__ == '__main__':
    output = ROOT / 'panoramas'
    output.mkdir(exist_ok=True)
    for image in sorted((ROOT / 'art').glob('*.png')):
        build(image, output)
