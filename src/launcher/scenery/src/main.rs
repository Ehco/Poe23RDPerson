use oozextract::Extractor;
use std::{env, fs, io::Write, path::Path};
mod scene_index;
mod scenes;
mod skies;
mod terrain;

// One nonblocking, non-serialized decoration template in the pinned 0.5.5h
// Steam asset bundle. The launcher checks both the complete input and output.
const OFFSET: usize = 198_997_215;
const SIZE: usize = 400;
const BLOCK: usize = 262_144;

fn word(bytes: &[u8], pos: usize) -> Result<usize, &'static str> {
    let word = bytes.get(pos..pos + 4).ok_or("Short scenery header")?;
    Ok(u32::from_le_bytes(word.try_into().unwrap()) as usize)
}

fn build(input: &Path, output: &Path, level: &str) -> Result<(), Box<dyn std::error::Error>> {
    let variant = match level {
        "1" => "2",
        "2" => "3",
        "3" => "4",
        "4" => "5",
        "5" => "Max",
        _ => return Err("Unknown scenery setting".into()),
    };
    let source = fs::read(input)?;
    if source.len() != 16_006_360 || word(&source, 36)? != 880 || word(&source, 40)? != BLOCK {
        return Err("Different scenery bundle revision".into());
    }
    let block = OFFSET / BLOCK;
    let entry = 60 + 4 * block;
    let mut start = 60 + 4 * 880;
    for i in 0..block {
        start += word(&source, 60 + 4 * i)?;
    }
    let end = start + word(&source, entry)?;
    let compressed = source.get(start..end).ok_or("Incomplete scenery block")?;
    let mut decoded = vec![0u8; BLOCK];
    if Extractor::new().read_from_slice(compressed, &mut decoded)? != BLOCK {
        return Err("Incomplete scenery data".into());
    }
    let at = OFFSET % BLOCK;
    let asset = &mut decoded[at..at + SIZE];
    let original: Vec<_> = asset
        .chunks_exact(2)
        .map(|w| u16::from_le_bytes([w[0], w[1]]))
        .collect();
    let definition = String::from_utf16(&original)?;
    if ![
        "no_serialise = true",
        "blocking = false",
        "static = true",
        "extends \"nothing\"",
    ]
    .iter()
    .all(|s| definition.contains(s))
    {
        return Err("Unexpected scenery definition".into());
    }
    let inheritance = format!(
        "\u{feff}version 3\r\nextends \"Metadata/MiscellaneousObjects/Doodad_Distant_{}\"\r\n",
        variant
    );
    for (chunk, unit) in asset
        .chunks_exact_mut(2)
        .zip(inheritance.encode_utf16().chain(std::iter::repeat(0x20)))
    {
        chunk.copy_from_slice(&unit.to_le_bytes());
    }
    let added = BLOCK + 2 - compressed.len();
    let mut output_header = source[..start].to_vec();
    for offset in [4, 28] {
        output_header[offset..offset + 4]
            .copy_from_slice(&((word(&source, offset)? + added) as u32).to_le_bytes());
    }
    output_header[entry..entry + 4].copy_from_slice(&((BLOCK + 2) as u32).to_le_bytes());
    let mut out = fs::OpenOptions::new()
        .create_new(true)
        .write(true)
        .open(output)?;
    out.write_all(&output_header)?;
    out.write_all(&[0xcc, compressed[1] & 0x7f])?;
    out.write_all(&decoded)?;
    out.write_all(&source[end..])?;
    out.sync_all()?;
    Ok(())
}

fn main() {
    let args: Vec<_> = env::args_os().skip(1).collect();
    let result = if args.len() == 8 && args[0] == "scenes" {
        let distance = args[5].to_string_lossy().parse().unwrap_or(u32::MAX);
        let decoration = args[6].to_string_lossy().parse().unwrap_or(u8::MAX);
        if args[7] != "0" && args[7] != "1" {
            std::process::exit(2);
        }
        scenes::build(
            Path::new(&args[1]),
            Path::new(&args[2]),
            Path::new(&args[3]),
            Path::new(&args[4]),
            distance,
            decoration,
            args[7] == "1",
        )
    } else if args.len() == 5 && args[0] == "skies" {
        skies::build(
            Path::new(&args[1]),
            Path::new(&args[2]),
            Path::new(&args[3]),
            Path::new(&args[4]),
        )
    } else if args.len() == 5 && args[0] == "terrain" {
        let distance = args[3].to_string_lossy().parse().unwrap_or(0);
        terrain::build(
            Path::new(&args[1]),
            Path::new(&args[2]),
            distance,
            &args[4].to_string_lossy(),
        )
    } else if args.len() == 3 {
        build(
            Path::new(&args[0]),
            Path::new(&args[1]),
            &args[2].to_string_lossy(),
        )
    } else {
        std::process::exit(2);
    };
    if let Err(e) = result {
        eprintln!("{e}");
        std::process::exit(1);
    }
}
