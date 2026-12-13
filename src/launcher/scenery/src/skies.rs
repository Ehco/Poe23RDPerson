//! Write a new archive without touching the installed Steam bundles.
use crate::scene_index::Result;
use std::{fs, io::Write, path::Path};

const BLOCK: usize = 262_144;

pub(super) fn emit(raw: &[u8], template: &[u8], dest: &Path) -> Result<()> {
    let count = raw.len().div_ceil(BLOCK);
    let mut header = vec![0; 60 + 4 * count];
    header[..60].copy_from_slice(template);
    let packed = raw.len() + 2 * count;
    for (offset, value) in [
        (0, raw.len()),
        (4, packed),
        (8, 48 + 4 * count),
        (20, raw.len()),
        (28, packed),
        (36, count),
        (40, BLOCK),
    ] {
        header[offset..offset + 4].copy_from_slice(&u32::try_from(value)?.to_le_bytes());
    }
    for (i, part) in raw.chunks(BLOCK).enumerate() {
        header[60 + 4 * i..64 + 4 * i]
            .copy_from_slice(&u32::try_from(part.len() + 2)?.to_le_bytes());
    }
    let mut file = fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(dest)?;
    file.write_all(&header)?;
    for part in raw.chunks(BLOCK) {
        file.write_all(&[0xcc, 0x0c])?;
        file.write_all(part)?;
    }
    file.sync_all()?;
    Ok(())
}
