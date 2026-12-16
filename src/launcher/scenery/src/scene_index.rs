use crate::word;
use oozextract::Extractor;
use std::collections::{HashMap, HashSet};
use std::error::Error;
use std::fs::File;
use std::io::{Read, Seek, SeekFrom};
use std::path::{Component, Path, PathBuf};

pub type Result<T> = std::result::Result<T, Box<dyn Error>>;

pub struct Bundle {
    file: File,
    pub header: [u8; 60],
    length: usize,
    block: usize,
    starts: Vec<u64>,
    cached: Option<(usize, Vec<u8>)>,
}

impl Bundle {
    pub fn open(path: &Path) -> Result<Self> {
        let mut file = File::open(path).map_err(|e| format!("{}: {e}", path.display()))?;
        let mut header = [0; 60];
        file.read_exact(&mut header)?;
        let length = word(&header, 0)?;
        let block = word(&header, 40)?;
        let count = word(&header, 36)?;
        if block == 0
            || block > 16 * 1024 * 1024
            || count == 0
            || count != length.div_ceil(block)
            || count > 1_000_000
        {
            return Err(format!("Unsupported block table in {}", path.display()).into());
        }
        let mut table = vec![0; 4 * count];
        file.read_exact(&mut table)?;
        let mut starts = vec![60 + table.len() as u64];
        for i in 0..count {
            let size = word(&table, i * 4)? as u64;
            if size == 0 || size > block as u64 + 256 {
                return Err("Invalid compressed block size".into());
            }
            starts.push(starts[i] + size);
        }
        if starts[count] != file.metadata()?.len() {
            return Err("Incomplete compressed archive".into());
        }
        Ok(Self {
            file,
            header,
            length,
            block,
            starts,
            cached: None,
        })
    }
    pub fn read(&mut self, offset: usize, size: usize) -> Result<Vec<u8>> {
        let end = offset
            .checked_add(size)
            .filter(|&v| v <= self.length)
            .ok_or("Asset outside local archive")?;
        let mut out = Vec::with_capacity(size);
        let mut pos = offset;
        while pos < end {
            let i = pos / self.block;
            if self.cached.as_ref().map(|v| v.0) != Some(i) {
                self.file.seek(SeekFrom::Start(self.starts[i]))?;
                let mut packed = vec![0; (self.starts[i + 1] - self.starts[i]) as usize];
                self.file.read_exact(&mut packed)?;
                let mut decoded = vec![0; self.block.min(self.length - i * self.block)];
                if Extractor::new().read_from_slice(&packed, &mut decoded)? != decoded.len() {
                    return Err("Incomplete asset block".into());
                }
                self.cached = Some((i, decoded));
            }
            let bytes = &self.cached.as_ref().unwrap().1;
            let from = pos % self.block;
            let n = (bytes.len() - from).min(end - pos);
            out.extend_from_slice(&bytes[from..from + n]);
            pos += n;
        }
        Ok(out)
    }
}

#[derive(Clone, Copy)]
pub struct Entry {
    pub group: usize,
    offset: usize,
    length: usize,
    row: usize,
}

pub struct Index {
    raw: Vec<u8>,
    groups: Vec<PathBuf>,
    dimensions: Vec<usize>,
    entries: HashMap<u64, Entry>,
    groups_end: usize,
    rows_end: usize,
    file_count: usize,
    root: PathBuf,
    current: Option<(usize, Bundle)>,
    pub header: [u8; 60],
}
impl Index {
    pub fn open(root: &Path, wanted: &HashSet<u64>) -> Result<Self> {
        let mut disk = Bundle::open(&root.join("_.index.bin"))?;
        // Patched indexes are identified by their contents, not by one release hash.
        // Cap the decoded input before allocating from an archive header.
        if disk.length > 512 * 1024 * 1024 {
            return Err("Unsupported Steam asset index size".into());
        }
        let raw = disk.read(0, disk.length)?;
        let header = disk.header;
        drop(disk);
        let n = word(&raw, 0)?;
        if n == 0 || n > 1_000_000 {
            return Err("Invalid bundle count in the asset index".into());
        }
        let mut at = 4;
        let mut groups = Vec::with_capacity(n);
        let mut dimensions = Vec::with_capacity(n);
        for _ in 0..n {
            let len = word(&raw, at)?;
            at += 4;
            if len > 4096 {
                return Err("Unsupported bundle name length".into());
            }
            let name = std::str::from_utf8(raw.get(at..at + len).ok_or("Short archive path")?)?;
            let rel = PathBuf::from(format!("{name}.bundle.bin"));
            if name.is_empty()
                || !rel.components().all(|c| matches!(c, Component::Normal(_)))
                || name.contains(':')
            {
                return Err("Unexpected archive location in asset index".into());
            }
            if name.eq_ignore_ascii_case("Poe2TpcSkies") {
                return Err(
                    "A scenery overlay is already registered in the installed index".into(),
                );
            }
            groups.push(rel);
            at += len;
            dimensions.push(word(&raw, at)?);
            at += 4;
        }
        let groups_end = at;
        let count = word(&raw, at)?;
        at += 4;
        let end = at
            .checked_add(count.checked_mul(20).ok_or("Index row count overflow")?)
            .filter(|&v| v <= raw.len())
            .ok_or("Short file table")?;
        let mut entries = HashMap::new();
        for (i, row) in raw[at..end].chunks_exact(20).enumerate() {
            let key = u64::from_be_bytes(row[..8].try_into()?);
            let entry = Entry {
                group: word(row, 8)?,
                offset: word(row, 12)?,
                length: word(row, 16)?,
                row: at + i * 20,
            };
            // Preserve unmodified rows only when their ranges are valid too.
            if entry.group >= n || entry.offset + entry.length > dimensions[entry.group] {
                return Err("An asset range is outside its installed bundle".into());
            }
            if !wanted.contains(&key) {
                continue;
            }
            if entry.length > 64 * 1024 * 1024 || entries.insert(key, entry).is_some() {
                return Err("Invalid or duplicate requested asset in the local index".into());
            }
        }
        Ok(Self {
            raw,
            groups,
            dimensions,
            entries,
            groups_end,
            rows_end: end,
            file_count: count,
            root: root.to_owned(),
            current: None,
            header,
        })
    }
    pub fn group(&self, id: u64) -> usize {
        self.entries.get(&id).map_or(usize::MAX, |r| r.group)
    }
    pub fn exists(&self, id: u64) -> bool {
        self.entries.contains_key(&id)
    }
    pub fn asset(&mut self, id: u64) -> Result<Vec<u8>> {
        let r = *self
            .entries
            .get(&id)
            .ok_or("Named asset absent from this index")?;
        if self.current.as_ref().map(|r| r.0) != Some(r.group) {
            let disk = Bundle::open(&self.root.join(&self.groups[r.group]))?;
            if disk.length != self.dimensions[r.group] {
                return Err(format!(
                    "Archive length differs from index: {}",
                    self.groups[r.group].display()
                )
                .into());
            }
            self.current = Some((r.group, disk));
        }
        self.current.as_mut().unwrap().1.read(r.offset, r.length)
    }
    pub fn overlay(mut self, locations: &[(u64, usize, usize)], length: usize) -> Result<Vec<u8>> {
        let name = b"Poe2TpcSkies";
        let group = u32::try_from(self.groups.len())?;
        let mut extras = Vec::new();
        let mut seen = HashSet::new();
        for &(id, offset, size) in locations {
            if !seen.insert(id) || offset + size > length {
                return Err("Invalid output asset range".into());
            }
            let mut row = [0u8; 20];
            row[..8].copy_from_slice(&id.to_be_bytes());
            row[8..12].copy_from_slice(&group.to_le_bytes());
            row[12..16].copy_from_slice(&u32::try_from(offset)?.to_le_bytes());
            row[16..].copy_from_slice(&u32::try_from(size)?.to_le_bytes());
            if let Some(old) = self.entries.get(&id) {
                self.raw[old.row..old.row + 20].copy_from_slice(&row);
            } else {
                extras.extend_from_slice(&row);
            }
        }
        let count = u32::try_from(self.file_count + extras.len() / 20)?;
        self.raw.splice(self.rows_end..self.rows_end, extras);
        let mut desc = Vec::new();
        desc.extend_from_slice(&(name.len() as u32).to_le_bytes());
        desc.extend_from_slice(name);
        desc.extend_from_slice(&u32::try_from(length)?.to_le_bytes());
        desc.extend_from_slice(&count.to_le_bytes());
        self.raw.splice(self.groups_end..self.groups_end + 4, desc);
        self.raw[..4].copy_from_slice(&(group + 1).to_le_bytes());
        Ok(self.raw)
    }
}
