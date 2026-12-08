use crate::word;
use oozextract::Extractor;
use std::{collections::BTreeMap, error::Error, fs, io::Write, path::Path};

type Result<T> = std::result::Result<T, Box<dyn Error>>;

pub fn build(input: &Path, output: &Path, distance: u32, fields: &str) -> Result<()> {
    if distance == 0 || distance > 100_000 {
        return Err("Terrain distance is outside the supported range".into());
    }
    let source = fs::read(input)?;
    let length = word(&source, 0)?;
    let count = word(&source, 36)?;
    let block = word(&source, 40)?;
    if block != 262_144 || count != length.div_ceil(block) || count == 0 {
        return Err("Unexpected terrain archive layout".into());
    }
    let header_len = 60 + 4 * count;
    let mut starts = vec![header_len];
    for index in 0..count {
        starts.push(starts[index] + word(&source, 60 + 4 * index)?);
    }
    if starts[count] != source.len() {
        return Err("Incomplete terrain archive".into());
    }
    let mut edits: BTreeMap<usize, Vec<u8>> = BTreeMap::new();
    for field in fields.split(',') {
        let location: Vec<usize> = field.split(':').map(str::parse).collect::<std::result::Result<_,_>>()?;
        let &[offset, width, stride] = location.as_slice() else { return Err("Invalid terrain field".into()); };
        if !(5..=64).contains(&width) || !matches!(stride, 1 | 2) {
            return Err("Invalid terrain number width".into());
        }
        let end = offset.checked_add(width * stride).ok_or("Invalid terrain field position")?;
        if end > length { return Err("Terrain field outside the archive".into()); }
        for index in offset / block..=(end - 1) / block {
            if let std::collections::btree_map::Entry::Vacant(slot) = edits.entry(index) {
                let mut raw = vec![0u8; block.min(length - index * block)];
                if Extractor::new().read_from_slice(&source[starts[index]..starts[index+1]], &mut raw)? != raw.len() {
                    return Err("Truncated terrain block".into());
                }
                slot.insert(raw);
            }
        }
        let byte = |at: usize| edits[&(at/block)][at%block];
        let mut original = String::with_capacity(width);
        for at in (offset..end).step_by(stride) {
            if !byte(at).is_ascii() || (stride == 2 && byte(at+1) != 0) {
                return Err("Invalid text in the camera distance field".into());
            }
            original.push(char::from(byte(at)));
        }
        let native: f64 = original.trim().parse()?;
        if !native.is_finite() || native <= 0.0 { return Err("Invalid map camera distance".into()); }
        if native >= f64::from(distance) { continue; }
        let replacement = format!("{distance:>width$}");
        if replacement.len() != width { return Err("Camera distance cannot fit in the map record".into()); }
        for (i, value) in replacement.bytes().enumerate() {
            let at = offset + i * stride;
            edits.get_mut(&(at/block)).unwrap()[at%block] = value;
        }
    }
    let mut header = source[..header_len].to_vec();
    let mut replacements = BTreeMap::new();
    let mut change = 0i64;
    for (index, raw) in edits {
        let prior = &source[starts[index]..starts[index+1]];
        let mut old = vec![0;raw.len()];
        Extractor::new().read_from_slice(prior, &mut old)?;
        if old == raw { continue; }
        let mut stored = Vec::with_capacity(raw.len()+2);
        stored.extend_from_slice(&[0xcc, prior[1] & 0x7f]);
        stored.extend_from_slice(&raw);
        if Extractor::new().read_from_slice(&stored, &mut old)? != raw.len() || old != raw {
            return Err("Terrain block failed its round trip".into());
        }
        let slot = 60 + 4 * index;
        header[slot..slot+4].copy_from_slice(&u32::try_from(stored.len())?.to_le_bytes());
        change += stored.len() as i64 - prior.len() as i64;
        replacements.insert(index, stored);
    }
    if replacements.is_empty() { return Ok(()); }
    for pos in [4, 28] {
        let size = u32::try_from(word(&source,pos)? as i64 + change)?;
        header[pos..pos+4].copy_from_slice(&size.to_le_bytes());
    }
    let mut result = fs::OpenOptions::new().write(true).create_new(true).open(output)?;
    result.write_all(&header)?;
    for i in 0..count {
        let data = replacements.get(&i).map(Vec::as_slice).unwrap_or(&source[starts[i]..starts[i+1]]);
        result.write_all(data)?;
    }
    result.sync_all()?;
    Ok(())
}
