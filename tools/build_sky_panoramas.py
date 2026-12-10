"""Encode sky art for the game's native panoramic sky material and streaming preview."""
import io
import struct
from pathlib import Path

import cv2
import numpy as np
from PIL import Image
from build_sky_textures import prepare_panorama, ROOT


def header(width, height, mips, preview):
    pixel = [32, 65, 0, 32, 255, 65280, 16711680, 4278190080] if preview else [32, 4, int.from_bytes(b'DX10', 'little'), 0, 0, 0, 0, 0]
    data = [124, 0x2100F if preview else 0x21007, height, width, width * 4 if preview else 0, 1, mips,
            *([0] * 11), *pixel, 0x401008, 0, 0, 0, 0]
    return b'DDS ' + struct.pack('<31I', *data) + (b'' if preview else struct.pack('<5I', 72, 3, 0, 1, 0))


def resize_panorama(sky, width, height, border):
    rgb = np.rint(cv2.resize(sky, (width, height), interpolation=cv2.INTER_AREA)).clip(0, 255).astype(np.uint8)
    count = min(border, width // 2)
    if count:
        left = rgb[:, :count].astype(np.uint16)
        right = rgb[:, -count:][:, ::-1].astype(np.uint16)
        join = ((left + right + 1) // 2).astype(np.uint8)
        rgb[:, :count] = join
        rgb[:, -count:] = join[:, ::-1]
    return rgb


def build(source, output):
    sky = prepare_panorama(source)
    width, height = 4096, 2048
    # Native-resolution pass: the source art is ~1774x887, so upscale once with
    # LANCZOS (INTER_AREA when a source is larger). Light ordered dither guards the
    # BC1 gradients; the per-mip border blend + seam asserts below stay as authored.
    if sky.shape[1] != width or sky.shape[0] != height:
        interp = cv2.INTER_AREA if (sky.shape[1] >= width and sky.shape[0] >= height) else cv2.INTER_LANCZOS4
        sky = cv2.resize(sky, (width, height), interpolation=interp).astype(np.float32)
    BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], dtype=np.float32) / 16.0 - 0.5
    sky = np.clip(sky + np.tile(BAYER, (height // 4, width // 4))[..., None] * 1.0, 0, 255)
    count = width.bit_length()
    body = bytearray(header(width, height, count, False))
    for level in range(count):
        w, h = max(1, width >> level), max(1, height >> level)
        rgb = resize_panorama(sky, w, h, 4)
        encoded = io.BytesIO()
        Image.fromarray(rgb).save(encoded, format='DDS', pixel_format='DXT1')
        encoded.seek(0)
        decoded = np.asarray(Image.open(encoded).convert('RGB'))
        assert np.array_equal(decoded[:, 0], decoded[:, -1]), (source, level)
        body.extend(encoded.getvalue()[128:])
    tiny = bytearray(header(16, 8, 5, True))
    for level in range(5):
        rgb = resize_panorama(sky, max(1, 16 >> level), max(1, 8 >> level), 1)
        assert np.array_equal(rgb[:, 0], rgb[:, -1]), (source, 'preview', level)
        tiny.extend(cv2.cvtColor(rgb, cv2.COLOR_RGB2RGBA).tobytes())
    (output / (source.stem + '.dds')).write_bytes(body)
    (output / (source.stem + '.dds.header')).write_bytes(struct.pack('<7I', 3, width, height, count, 205, len(tiny), len(body)) + tiny)
    print(source.stem, len(body), '12 panorama and 5 streaming preview joins checked')


if __name__ == '__main__':
    output = ROOT / 'panoramas'
    output.mkdir(exist_ok=True)
    for image in sorted((ROOT / 'art').glob('*.png')):
        build(image, output)
