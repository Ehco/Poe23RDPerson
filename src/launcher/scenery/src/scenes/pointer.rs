//! Optional marker for the default in-game cursor. The launcher draws a fixed
//! reference in orbit and a free pointer in menus. Keep a small fallback point
//! on the actual cursor so fullscreen and launcher failures stay recoverable.
//! No Windows cursor, account cosmetics or original game artwork are changed.
use super::{digest, Index, Overlay, Result};

// Only the default idle, click and hover images from Steam build 27353744.
const DEFAULTS: &[(u64, usize, usize, &str)] = &[
    (
        0x11c4ccc30ff3d041,
        128,
        128,
        "87de5a17917a462ab50e4e5340922199a4373ecc30679194c81197cf30be3716",
    ), // art/2dart/cursors/default.bmp
    (
        0xdbf7ecfedd76da08,
        128,
        128,
        "fe01e0825e3ced0169a858fb055829ab1bfa23fb104fec72a24d9defb12f46ad",
    ), // art/2dart/cursors/default_click.bmp
    (
        0x352fff5ce5a9a67e,
        128,
        128,
        "8e6f7ac174f912eedb9f77325441b29bc557fd833b8388da4fe4c8fe92cf2843",
    ), // art/2dart/cursors/default_hover.bmp
    (
        0x72d3b0257563d735,
        48,
        48,
        "2e19f13f4bd0ce1b6b5b3035f0b2cc9c861113fed4c4e111f949649e2c4c1705",
    ), // art/2dart/cursors/default_48x48.bmp
    (
        0xd34d176123274453,
        48,
        48,
        "ae4d9873d93d7c333b85d34af24d098046fbd051416cd821b00bb611459bacd5",
    ), // art/2dart/cursors/default_48x48_click.bmp
    (
        0x57d8a662c1faa12a,
        48,
        48,
        "433d24a561020f72e8d84b891ff50ff3e9554b8160f8d4ed130cb80c1912619e",
    ), // art/2dart/cursors/default_48x48_hover.bmp
    (
        0xbcf7d4a03e986891,
        25,
        32,
        "4834e79da73dad5582fb1e310cc09e23086a3b54419391b381dbb9bf20cd8a43",
    ), // art/2dart/cursors/default_32x32.bmp
    (
        0x6dbd5139dc7f7013,
        25,
        32,
        "1ca362c173bc1155f1ea1016e190c668e5a53ebc95225efbae06cc4c4c427748",
    ), // art/2dart/cursors/default_32x32_click.bmp
    (
        0xa24066cb83636d85,
        25,
        32,
        "89a0de48705bf80c5ac9dd88b93655190760af8552638443182e93db150e0904",
    ), // art/2dart/cursors/default_32x32_hover.bmp
];

pub(super) fn ids() -> impl Iterator<Item = u64> {
    DEFAULTS.iter().map(|row| row.0)
}

// Generate our own bottom-up BGRA BITMAPV5HEADER image with the same canvas
// dimensions. The original image is used only to verify the build.
fn marker(width: usize, height: usize) -> Vec<u8> {
    const START: usize = 14 + 124;
    let size = width * height * 4;
    let mut bmp = vec![0u8; START + size];
    bmp[..2].copy_from_slice(b"BM");
    for (at, value) in [
        (2, (size + START) as u32),
        (10, START as u32),
        (14, 124),
        (18, width as u32),
        (22, height as u32),
        (26, (32 << 16) | 1),
        (30, 3),
        (34, size as u32),
        (54, 0x00ff0000),
        (58, 0x0000ff00),
        (62, 0x000000ff),
        (66, 0xff000000),
        (70, 0x73524742),
        (122, 4),
    ] {
        bmp[at..at + 4].copy_from_slice(&value.to_le_bytes());
    }
    let radius = (height / 18).max(2);
    for y in 0..=radius * 2 {
        for x in 0..=radius * 2 {
            let square = x.abs_diff(radius).pow(2) + y.abs_diff(radius).pow(2);
            if square <= radius * radius {
                let off = START + ((height - 1 - y) * width + x) * 4;
                let color = if square * 2 <= radius * radius {
                    [205, 240, 255, 112]
                } else {
                    [12, 12, 12, 96]
                };
                bmp[off..off + 4].copy_from_slice(&color);
            }
        }
    }
    bmp
}

pub(super) fn apply(index: &mut Index, out: &mut Overlay) -> Result<()> {
    for &(id, width, height, sha) in DEFAULTS {
        if digest(&index.asset(id)?) != sha {
            return Err("Default cursor differs from the Steam 1.0.0 version".into());
        }
        out.add(id, &marker(width, height));
    }
    println!("Pointer: steady reticle with a small fallback point for the default game cursor.");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn default_marker_is_small_bgra_and_visible_on_every_canvas() {
        let unique = ids().collect::<std::collections::HashSet<_>>();
        assert_eq!(unique.len(), 9);
        for &(_, w, h, hash) in DEFAULTS {
            assert_eq!(hash.len(), 64);
            let data = marker(w, h);
            let field = |i: usize| u32::from_le_bytes(data[i..i + 4].try_into().unwrap()) as usize;
            assert_eq!(&data[..2], b"BM");
            assert_eq!(field(2), data.len());
            assert_eq!(field(10), 138);
            assert_eq!(field(18), w);
            assert_eq!(field(22), h);
            assert_eq!(field(34), w * h * 4);
            let pixels = data[138..]
                .chunks_exact(4)
                .filter(|pixel| pixel[3] > 0)
                .count();
            assert!(pixels > 4 && pixels * 32 < w * h);
        }
    }
}
