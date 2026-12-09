"""Encode sky art for the game's native panoramic sky material and streaming preview.

BC7_UNORM_SRGB (dxgi 99) via the vendored DirectXTex texconv (tools/texconv.exe):
8 bpp block compression with clean gradients. The old BC1 (4 bpp, 5-bit endpoints)
banded badly on the smooth sky gradients the domes are made of; BC7 keeps them
smooth without leaning on dither. The streaming preview tier stays a tiny 32-bit
texture exactly as before.
"""
import io
import struct
import subprocess
import tempfile
from pathlib import Path

import cv2
import numpy as np
from PIL import Image
from build_sky_textures import prepare_panorama, ROOT

TEXCONV = Path(__file__).resolve().parent / "texconv.exe"
WIDTH, HEIGHT = 4096, 2048


def header(width, height, mips, preview):
    # The dome shows BC7_UNORM_SRGB (dxgi 99) exactly as authored; the preview tier
    # stays a tiny 32-bit texture as before.
    pixel = [32, 65, 0, 32, 255, 65280, 16711680, 4278190080] if preview else [32, 4, int.from_bytes(b"DX10", "little"), 0, 0, 0, 0, 0]
    data = [124, 0x2100F if preview else 0x21007, height, width, (width * 4 if preview else 0), 1, mips,
            *([0] * 11), *pixel, 0x401008, 0, 0, 0, 0]
    return b"DDS " + struct.pack("<31I", *data) + (b"" if preview else struct.pack("<5I", 99, 3, 0, 1, 0))


def encode_bc7(sky):
    """sky: HxWx3 uint8 (prepped, dithered, seam-matched) -> packed mip-chain bytes.

    texconv writes a standard 128-byte-header DDS; the game container wants the
    header rebuilt by header() plus the raw mip chain, so strip texconv's header
    after verifying format, mip count and the vertical seam.
    """
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "in.png"
        Image.fromarray(sky).save(src)
        out = Path(td) / "o"
        out.mkdir()
        subprocess.run([str(TEXCONV), "-y", "-m", "13", "-f", "BC7_UNORM_SRGB", "-ft", "DDS",
                        str(src), "-o", str(out)], check=True, capture_output=True)
        dds = (out / "in.dds").read_bytes()
        assert dds[:4] == b"DDS " and dds[84:88] == b"DX10", "not a DX10-header DDS"
        assert struct.unpack_from("<I", dds, 28)[0] == 13, "mip count != 13"
        assert struct.unpack_from("<I", dds, 128)[0] == 99, "not BC7_UNORM_SRGB"
        dec = np.asarray(Image.open(io.BytesIO(dds)).convert("RGB")).astype(np.int16)
        # BC7 quantises the wrap-boundary blocks independently, so the seam can land
        # +-1/255 off on a few rows (invisible under dome fog + dither); require <=2.
        assert int(np.abs(dec[:, 0] - dec[:, -1]).max()) <= 2, "vertical seam mismatch after BC7"
        return dds[128:]


def build(source, output):
    sky = prepare_panorama(source)
    # Generated art may be smaller or larger than the target (Poly Haven 8K downsamples,
    # older 1774x887 art upscales); resample once, in the right direction.
    if sky.shape[1] != WIDTH or sky.shape[0] != HEIGHT:
        interp = cv2.INTER_AREA if (sky.shape[1] >= WIDTH and sky.shape[0] >= HEIGHT) else cv2.INTER_LANCZOS4
        sky = cv2.resize(sky, (WIDTH, HEIGHT), interpolation=interp)
    sky = sky.astype(np.float32)
    # Light ordered dither: BC7 needs far less than the old BC1 encoder, but the
    # smoothest gradients still benefit from breaking any residual 8-bit banding.
    BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], dtype=np.float32) / 16.0 - 0.5
    rgb = sky + np.tile(BAYER, (HEIGHT // 4, WIDTH // 4))[..., None] * 1.0
    rgb = np.clip(rgb, 0, 255).astype(np.uint8)
    # Match the wrap seam columns exactly before encoding.
    edge = (rgb[:, 0].astype(float) + rgb[:, -1]) * 0.5
    rgb[:, :min(4, WIDTH)] = rgb[:, -min(4, WIDTH):] = edge.astype(np.uint8)[:, None]
    body = encode_bc7(rgb)
    count = WIDTH.bit_length()
    tiny = bytearray(header(16, 8, 5, True))
    for level in range(5):
        w, h = max(1, 16 >> level), max(1, 8 >> level)
        step = Image.fromarray(rgb).resize((w, h))
        tiny.extend(np.asarray(step.convert("RGBA")).tobytes())
    (output / (source.stem + ".dds")).write_bytes(bytearray(header(WIDTH, HEIGHT, count, False)) + body)
    (output / (source.stem + ".dds.header")).write_bytes(
        struct.pack("<7I", 3, WIDTH, HEIGHT, count, 205, len(tiny), len(body)) + bytes(tiny))
    print(source.stem, len(body), "bytes BC7; format+mips+seam checked")


if __name__ == "__main__":
    output = ROOT / "panoramas"
    output.mkdir(exist_ok=True)
    for image in sorted((ROOT / "art").glob("*.png")):
        build(image, output)
