"""Render docs/readme-notes.png — the README hero banner.

Rebuild after editing the copy, the palette art, or the fonts:

    python tools/make_readme_banner.py

Requires Pillow. Fonts: Windows Segoe UI (C:/Windows/Fonts).
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "docs" / "readme-notes.png"
ART = ROOT / "src" / "launcher" / "skies" / "art"
FONTS = Path("C:/Windows/Fonts")

W, H = 1400, 600
BG = (16, 14, 11)        # warm near-black, PoE-ish
GOLD = (201, 168, 106)
GOLD_DIM = (122, 100, 63)
PURPLE = (158, 140, 255)
RED = (240, 84, 90)
MUTED = (158, 146, 128)


def font(name: str, size: int) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(str(FONTS / name), size)


def center(d: ImageDraw.ImageDraw, y: int, text: str, f, fill) -> None:
    d.text((W // 2, y), text, font=f, fill=fill, anchor="mm")


def main() -> None:
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)

    # frame hairlines
    d.rectangle([0, 0, W - 1, 2], fill=GOLD_DIM)
    d.rectangle([0, H - 3, W - 1, H - 1], fill=GOLD_DIM)

    # wordmark + tagline
    center(d, 60, "Poe2Tpc", font("segoeuib.ttf", 52), GOLD)
    center(d, 110, "Third-person camera  ·  13-sky area pack  ·  Path of Exile 2",
           font("segoeui.ttf", 25), MUTED)

    # community note (purple)
    note_f = font("segoeui.ttf", 26)
    center(d, 176, "We built this program because we saw others making similar projects", note_f, PURPLE)
    center(d, 210, "but nobody had made theirs public — so we made it ourselves.", note_f, PURPLE)
    center(d, 244, "Please feel free to contribute work or suggestions; we hope you enjoy it.", note_f, PURPLE)

    # GGG disclaimer (red double-stroke box)
    box_f = font("segoeuib.ttf", 27)
    x1, y1, x2, y2 = 150, 284, W - 150, 424
    d.rounded_rectangle([x1, y1, x2, y2], radius=22, outline=RED, width=3)
    d.rounded_rectangle([x1 + 8, y1 + 8, x2 - 8, y2 - 8], radius=16, outline=RED, width=2)
    mid = (y1 + y2) // 2
    center(d, mid - 36, "This mod was not made with permission of GGG, and we do not promise", box_f, RED)
    center(d, mid, "the safety of anybody who uses it — but we do use it ourselves,", box_f, RED)
    center(d, mid + 36, "if that says anything.", box_f, RED)

    # 13-sky strip: top-centre crop of each source art (detail lives in the TOP half)
    cells = sorted(ART.glob("*.png"))
    if len(cells) != 13:
        raise SystemExit(f"expected 13 sky arts in {ART}, found {len(cells)}")
    cw, ch, gap = 96, 54, 7
    total = len(cells) * cw + (len(cells) - 1) * gap
    x0 = (W - total) // 2
    y0 = 464
    for i, p in enumerate(cells):
        im = Image.open(p).convert("RGB")
        w, h = im.size
        # keep the target aspect (96:54) so nothing squashes
        crop_w = int(h * 0.40 * (cw / ch))
        cx = (w - crop_w) // 2
        crop = im.crop((cx, int(h * 0.04), cx + crop_w, int(h * 0.44)))
        crop = crop.resize((cw, ch), Image.Resampling.LANCZOS)
        x = x0 + i * (cw + gap)
        img.paste(crop, (x, y0))
        d.rectangle([x - 1, y0 - 1, x + cw, y0 + ch], outline=GOLD_DIM, width=1)

    # footer
    center(d, 556, "MIT  ·  research-only injectable  ·  pairs with LocalExile2 "
                   "(offline Path of Exile 2)  ·  Ghidra + Codex + ImageGen",
           font("segoeui.ttf", 21), MUTED)

    img.save(OUT)
    print(f"wrote {OUT} ({W}x{H})")


if __name__ == "__main__":
    main()