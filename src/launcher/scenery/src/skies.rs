use crate::word;
use oozextract::Extractor;
use std::{
    collections::HashMap,
    error::Error,
    fs,
    io::Write,
    path::{Component, Path},
};

type Result<T> = std::result::Result<T, Box<dyn Error>>;
const BLOCK: usize = 262_144;

struct Archive {
    bytes: Vec<u8>,
    length: usize,
    starts: Vec<usize>,
    cached: Option<(usize, Vec<u8>)>,
}

impl Archive {
    fn open(path: &Path) -> Result<Self> {
        let bytes = fs::read(path)?;
        let length = word(&bytes, 0)?;
        let count = word(&bytes, 36)?;
        if word(&bytes, 40)? != BLOCK || length.div_ceil(BLOCK) != count || count == 0 {
            return Err("Unexpected source archive layout".into());
        }
        let mut starts = vec![60 + 4 * count];
        for i in 0..count {
            starts.push(starts[i] + word(&bytes, 60 + 4 * i)?);
        }
        if starts[count] != bytes.len() {
            return Err("Incomplete source archive".into());
        }
        Ok(Self {
            bytes,
            length,
            starts,
            cached: None,
        })
    }

    fn append(&mut self, mut offset: usize, len: usize, dest: &mut Vec<u8>) -> Result<()> {
        let end = offset
            .checked_add(len)
            .filter(|&n| n <= self.length)
            .ok_or("Sky copy outside source")?;
        while offset < end {
            let index = offset / BLOCK;
            if self.cached.as_ref().map(|c| c.0) != Some(index) {
                let mut raw = vec![0; BLOCK.min(self.length - index * BLOCK)];
                let block = &self.bytes[self.starts[index]..self.starts[index + 1]];
                if Extractor::new().read_from_slice(block, &mut raw)? != raw.len() {
                    return Err("Incomplete sky source".into());
                }
                self.cached = Some((index, raw));
            }
            let raw = &self.cached.as_ref().unwrap().1;
            let start = offset % BLOCK;
            let size = (end - offset).min(raw.len() - start);
            dest.extend_from_slice(&raw[start..start + size]);
            offset += size;
        }
        Ok(())
    }
}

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

pub fn build(root: &Path, recipe: &Path, index: &Path, bundle: &Path) -> Result<()> {
    let literals = fs::read(recipe.join("literals.bin"))?;
    let original = Archive::open(&root.join("_.index.bin"))?;
    let header = original.bytes[..60].to_vec();
    let mut archives = HashMap::from([(String::from("_.index.bin"), original)]);
    for (instructions, dest) in [("index.tsv", index), ("bundle.tsv", bundle)] {
        let mut output = Vec::new();
        for line in fs::read_to_string(recipe.join(instructions))?.lines() {
            let fields: Vec<_> = line.split('\t').collect();
            match fields.as_slice() {
                ["L", pos, len] => {
                    let pos = pos.parse::<usize>()?;
                    let end = pos
                        .checked_add(len.parse()?)
                        .ok_or("Sky literal range overflow")?;
                    output.extend_from_slice(literals.get(pos..end).ok_or("Invalid sky literal")?);
                }
                ["C", name, pos, len] => {
                    let rel = Path::new(name);
                    if !rel.components().all(|c| matches!(c, Component::Normal(_))) {
                        return Err("Invalid archive path".into());
                    }
                    if !archives.contains_key(*name) {
                        archives.insert(name.to_string(), Archive::open(&root.join(rel))?);
                    }
                    archives.get_mut(*name).unwrap().append(
                        pos.parse()?,
                        len.parse()?,
                        &mut output,
                    )?;
                }
                _ => return Err("Invalid sky recipe".into()),
            }
        }
        emit(&output, &header, dest)?;
        archives.clear();
    }
    Ok(())
}
