//! Steam 1.0.0 local camera and scenery generator.
use std::{env, path::Path};
mod scene_index;
mod scenes;
mod skies;

fn word(bytes: &[u8], pos: usize) -> Result<usize, &'static str> {
    let word = bytes.get(pos..pos + 4).ok_or("Short scenery header")?;
    Ok(u32::from_le_bytes(word.try_into().unwrap()) as usize)
}

fn main() {
    let args: Vec<_> = env::args_os().skip(1).collect();
    if !(12..=13).contains(&args.len()) || args[0] != "view" || (args[7] != "0" && args[7] != "1") {
        eprintln!(
            "Expected view, archive directory, recipe, output paths and validated 1.0.0 options"
        );
        std::process::exit(2);
    }
    let view = scenes::View::parse(&args[8..]).unwrap_or_else(|e| {
        eprintln!("{e}");
        std::process::exit(2);
    });
    let result = scenes::build(
        Path::new(&args[1]),
        Path::new(&args[2]),
        Path::new(&args[3]),
        Path::new(&args[4]),
        args[5].to_string_lossy().parse().unwrap_or(u32::MAX),
        args[6].to_string_lossy().parse().unwrap_or(u8::MAX),
        args[7] == "1",
        view,
    );
    if let Err(e) = result {
        eprintln!("{e}");
        std::process::exit(1);
    }
}
