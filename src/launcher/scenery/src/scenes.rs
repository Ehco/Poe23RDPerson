use crate::scene_index::{Index, Result};
mod pointer;
mod view;
use crate::skies::emit;
use serde::Deserialize;
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::{
    collections::{BTreeMap, HashMap, HashSet},
    fs,
    path::Path,
};
pub use view::View;

#[derive(Deserialize)]
struct Source {
    id: String,
    name: String,
    sha256: String,
}
#[derive(Deserialize)]
struct Part {
    source: Option<String>,
    offset: Option<usize>,
    literal: Option<usize>,
    length: usize,
}
#[derive(Deserialize)]
struct Asset {
    id: String,
    name: String,
    parts: Vec<Part>,
}
#[derive(Deserialize)]
struct Scene {
    id: String,
    name: String,
    sky: String,
    terrain: bool,
    #[serde(default)]
    inherited_terrain: bool,
    weather: Option<String>,
    weather_id: Option<String>,
    wrapped: Option<String>,
    wrapped_id: Option<String>,
}
#[derive(Deserialize)]
struct Decoration {
    id: String,
    sha256: String,
}
#[derive(Deserialize)]
struct Weather {
    id: String,
    name: String,
}
#[derive(Deserialize)]
struct Recipe {
    version: Option<String>,
    camera: Option<Source>,
    sources: Vec<Source>,
    assets: Vec<Asset>,
    scenes: Vec<Scene>,
    decoration: Decoration,
    #[serde(default)]
    props: Vec<Source>,
    fog_weather: Vec<Weather>,
}

fn key(s: &str) -> Result<u64> {
    if s.len() != 16 {
        return Err("Invalid asset identifier".into());
    }
    Ok(u64::from_str_radix(s, 16)?)
}
fn digest(bytes: &[u8]) -> String {
    format!("{:x}", Sha256::digest(bytes))
}

struct Text {
    data: String,
    wide: bool,
    bom: bool,
}
impl Text {
    fn read(bytes: &[u8]) -> Result<Self> {
        let wide = bytes.starts_with(&[255, 254]) || bytes.get(1) == Some(&0);
        let text = if wide {
            if bytes.len() % 2 != 0 {
                return Err("Odd UTF-16 size".into());
            }
            let u: Vec<_> = bytes
                .chunks_exact(2)
                .map(|p| u16::from_le_bytes([p[0], p[1]]))
                .collect();
            String::from_utf16(&u)?
        } else {
            std::str::from_utf8(bytes)?.to_owned()
        };
        let bom = text.starts_with('\u{feff}');
        Ok(Self {
            data: text.trim_start_matches('\u{feff}').to_owned(),
            wide,
            bom,
        })
    }
    fn encode(&self, body: &str) -> Vec<u8> {
        let s = if self.bom {
            format!("\u{feff}{body}")
        } else {
            body.to_owned()
        };
        if self.wide {
            s.encode_utf16().flat_map(u16::to_le_bytes).collect()
        } else {
            s.into_bytes()
        }
    }
}
fn section(text: &str, section: &str) -> Option<(usize, usize)> {
    for (at, _) in text.match_indices(section) {
        let start = text[..at].rfind('\n').map_or(0, |i| i + 1);
        if !text[start..at].trim().is_empty() {
            continue;
        }
        let following = &text[at + section.len()..];
        if following.trim_start().starts_with('{') {
            return Some((at, text.len() - following.trim_start().len() + 1));
        }
    }
    None
}
fn weather_clone(bytes: &[u8], sky: &str) -> Result<Vec<u8>> {
    let native = Text::read(bytes)?;
    if !native.data.trim_start().starts_with("version ") {
        return Err("Unknown area weather format".into());
    }
    let attach = format!("\r\n\tattached_object = \"<root> metadata/poe2tpcskies/{sky}.ao\"\r\n");
    let mut body = native.data.clone();
    if let Some((_, pos)) = section(&body, "AttachedAnimatedObject") {
        body.insert_str(pos, &attach);
    } else {
        let pos = section(&body, "client").map_or(body.trim_end().len(), |v| v.0);
        body.insert_str(
            pos,
            &format!("AttachedAnimatedObject\r\n{{{attach}}}\r\n\r\n"),
        );
    }
    Ok(native.encode(&body))
}
fn extend_prop(bytes: &[u8], distance: u8) -> Result<Option<Vec<u8>>> {
    let text = Text::read(bytes)?;
    let mut body = text.data.clone();
    const CALL: &str = "SetExtraTileActivationDistance(";
    if let Some((_, after)) = body.split_once(CALL) {
        let number = after.trim_start();
        let digits = number.bytes().take_while(u8::is_ascii_digit).count();
        let rest = number[digits..].trim_start();
        if digits == 0 || after.contains(CALL) || !(rest.starts_with(',') || rest.starts_with(')'))
        {
            return Err("Unrecognized decoration distance event".into());
        }
        if number[..digits].parse::<u8>()? >= distance {
            return Ok(None);
        }
        let start = body.len() - number.len();
        body.replace_range(start..start + digits, &distance.to_string());
    } else {
        let (_, pos) = section(&body, "client").ok_or("Missing client scenery section")?;
        if section(&body[pos..], "BaseEvents").is_some() {
            return Err("Unrecognized client decoration events".into());
        }
        // Use the same local post-generation event as TileUpperDoodad_ExtendDistance.
        body.insert_str(pos, &format!(
            "\r\n\tBaseEvents\r\n\t{{\r\n\t\tpost_generation = {{ {CALL} {distance}, 0 ); }}\r\n\t}}\r\n"
        ));
    }
    Ok(Some(text.encode(&body)))
}
fn strip_weather_fog(bytes: &[u8]) -> Result<Vec<u8>> {
    let native = Text::read(bytes)?;
    let mut body = native.data.clone();
    if !body
        .to_ascii_lowercase()
        .contains("art/models/effects/enviro_effects/fogs/screenspaceweathereffect.fmt")
    {
        return Err("Local weather mesh differs".into());
    }
    for label in ["AnimatedRender", "FixedMesh"] {
        let (start, open) = section(&body, label).ok_or("Unknown weather layout")?;
        let mut nesting = 1;
        let mut quote = None;
        let mut escape = false;
        let mut end = None;
        for (i, ch) in body[open..].char_indices() {
            if escape {
                escape = false;
                continue;
            }
            if let Some(q) = quote {
                if ch == '\\' {
                    escape = true;
                } else if ch == q {
                    quote = None;
                }
                continue;
            }
            match ch {
                '\'' | '"' => quote = Some(ch),
                '{' => nesting += 1,
                '}' => {
                    nesting -= 1;
                    if nesting == 0 {
                        end = Some(open + i + 1);
                        break;
                    }
                }
                _ => {}
            }
        }
        body.replace_range(start..end.ok_or("Incomplete weather section")?, "");
    }
    Ok(native.encode(&body))
}
fn clear_environment_fog(view: &mut Value) -> Result<()> {
    let root = view.as_object_mut().ok_or("Expected map fog settings")?;
    let fog = root
        .entry("fog")
        .or_insert_with(|| json!({}))
        .as_object_mut()
        .ok_or("Unexpected fog layer")?;
    fog.insert("linear_fog_is_enabled".into(), json!(false));
    fog.insert("exp_fog_is_enabled".into(), json!(false));
    let screen = root
        .entry("screenspace_fog")
        .or_insert_with(|| json!({}))
        .as_object_mut()
        .ok_or("Unexpected screen fog")?;
    screen.insert("ssf_color_alpha".into(), json!(0.0));
    Ok(())
}
fn parse_environment(text: &str) -> Result<Value> {
    if let Ok(value) = serde_json::from_str(text) {
        return Ok(value);
    }
    // Two stock environments contain a trailing comma. Preserve quoted strings verbatim.
    let bytes = text.as_bytes();
    let mut result = Vec::with_capacity(bytes.len());
    let (mut quoted, mut escape) = (false, false);
    for (i, &b) in bytes.iter().enumerate() {
        if quoted {
            if escape {
                escape = false;
            } else if b == b'\\' {
                escape = true;
            } else if b == b'"' {
                quoted = false;
            }
        } else if b == b'"' {
            quoted = true;
        } else if b == b','
            && matches!(
                bytes[i + 1..].iter().find(|c| !c.is_ascii_whitespace()),
                Some(b'}' | b']')
            )
        {
            continue;
        }
        result.push(b);
    }
    Ok(serde_json::from_slice(&result)?)
}
fn configure(
    view: &mut Value,
    distance: u32,
    sky: Option<&str>,
    inherited: bool,
) -> Result<(bool, Option<f64>)> {
    let mut changed = false;
    let mut far = None;
    if let Some(camera) = view.get_mut("camera").and_then(Value::as_object_mut) {
        // This is the lowest explicit distance compared with the inherited
        // camera in the same Red Vale instance. Lower settings keep inheritance.
        if inherited
            && distance >= 3400
            && !camera.contains_key("far_plane")
            && !camera.contains_key("far_plane_zoomed")
        {
            camera.insert("far_plane".into(), json!(distance));
            changed = true;
        }
        for k in ["far_plane", "far_plane_zoomed"] {
            if let Some(old) = camera
                .get(k)
                .and_then(Value::as_f64)
                .filter(|f| f.is_finite() && *f > 0.0)
            {
                let value = old.max(f64::from(distance));
                if value > old {
                    camera.insert(k.into(), json!(distance));
                    changed = true;
                }
                if k == "far_plane" {
                    far = Some(value);
                }
            }
        }
    }
    if let Some(path) = sky {
        let area = view
            .as_object_mut()
            .ok_or("Expected map environment object")?
            .entry("area")
            .or_insert_with(|| json!({}));
        area.as_object_mut()
            .ok_or("Expected map area settings")?
            .insert("player_environment_ao".into(), json!(path));
    }
    Ok((changed, far))
}

#[derive(Default)]
struct Overlay {
    contents: Vec<u8>,
    offsets: Vec<(u64, usize, usize)>,
}
impl Overlay {
    fn add(&mut self, id: u64, data: &[u8]) {
        self.offsets.push((id, self.contents.len(), data.len()));
        self.contents.extend_from_slice(data);
    }
}
fn render_skies(index: &mut Index, recipe: &Recipe, literals: &[u8]) -> Result<Overlay> {
    let mut source = HashMap::new();
    for s in &recipe.sources {
        let bytes = index
            .asset(key(&s.id)?)
            .map_err(|e| format!("{}: {e}", s.name))?;
        if digest(&bytes) != s.sha256 {
            return Err(format!("Sky material revision changed: {}", s.name).into());
        }
        source.insert(s.id.as_str(), bytes);
    }
    let mut out = Overlay::default();
    for item in &recipe.assets {
        let id = key(&item.id)?;
        if index.exists(id) {
            return Err(format!("Existing custom asset: {}", item.name).into());
        }
        let mut bytes = Vec::new();
        for part in &item.parts {
            let (data, pos) = match (&part.source, part.offset, part.literal) {
                (Some(id), Some(offset), None) => (
                    source
                        .get(id.as_str())
                        .ok_or("Unknown art source")?
                        .as_slice(),
                    offset,
                ),
                (None, None, Some(offset)) => (literals, offset),
                _ => return Err("Invalid art operation".into()),
            };
            let end = pos.checked_add(part.length).ok_or("Invalid art offset")?;
            bytes.extend_from_slice(data.get(pos..end).ok_or("Short art source")?);
        }
        out.add(id, &bytes);
    }
    Ok(out)
}

pub fn build(
    root: &Path,
    recipe_dir: &Path,
    index_out: &Path,
    bundle_out: &Path,
    distance: u32,
    decoration: u8,
    clear_fog: bool,
    view: View,
) -> Result<()> {
    if distance > 19800 || decoration > 5 {
        return Err("Invalid scenery preferences".into());
    }
    let filename = "scenes-1.0.0.json";
    let mut recipe: Recipe = serde_json::from_slice(&fs::read(recipe_dir.join(filename))?)?;
    let mut wanted = HashSet::new();
    for id in recipe
        .sources
        .iter()
        .map(|s| &s.id)
        .chain(recipe.assets.iter().map(|s| &s.id))
        .chain(recipe.scenes.iter().map(|s| &s.id))
        .chain(recipe.scenes.iter().filter_map(|s| s.weather_id.as_ref()))
        .chain(recipe.scenes.iter().filter_map(|s| s.wrapped_id.as_ref()))
        .chain(recipe.fog_weather.iter().map(|s| &s.id))
        .chain(recipe.props.iter().map(|s| &s.id))
        .chain(recipe.camera.iter().map(|s| &s.id))
        .chain([&recipe.decoration.id])
    {
        wanted.insert(key(id)?);
    }
    if view.reticle {
        wanted.extend(pointer::ids());
    }
    let mut index = Index::open(root, &wanted)?;
    let mut warnings = Vec::new();
    let mut out = if !view.skies {
        Overlay::default()
    } else {
        match render_skies(
            &mut index,
            &recipe,
            &fs::read(recipe_dir.join("scene-art.bin"))?,
        ) {
            Ok(v) => v,
            Err(e) => {
                warnings.push(e.to_string());
                Overlay::default()
            }
        }
    };
    let sky_resources = !out.offsets.is_empty();
    view.apply(&recipe, &mut index, &mut out)?;
    let camera_changed = view.enabled();
    let mut cleared_weather = HashMap::new();
    if clear_fog {
        for asset in &recipe.fog_weather {
            let id = key(&asset.id)?;
            if !index.exists(id) {
                continue;
            }
            match index.asset(id).and_then(|data| strip_weather_fog(&data)) {
                Ok(bytes) => {
                    out.add(id, &bytes);
                    cleared_weather.insert(id, bytes);
                }
                Err(e) => warnings.push(format!("{}: {e}", asset.name)),
            }
        }
    }
    let mut clones = HashMap::new();
    if sky_resources {
        for s in &recipe.scenes {
            if let (Some(source), Some(target)) = (&s.weather_id, &s.wrapped_id) {
                let id = key(target)?;
                if clones.contains_key(&id) {
                    continue;
                }
                let result = (|| -> Result<Vec<u8>> {
                    if index.exists(id) {
                        return Err("Existing custom weather name".into());
                    }
                    let reference = key(source)?;
                    if let Some(bytes) = cleared_weather.get(&reference) {
                        weather_clone(bytes, &s.sky)
                    } else {
                        weather_clone(&index.asset(reference)?, &s.sky)
                    }
                })();
                match result {
                    Ok(bytes) => {
                        out.add(id, &bytes);
                        clones.insert(id, true);
                    }
                    Err(e) => {
                        warnings.push(format!("{}: {e}", s.name));
                        clones.insert(id, false);
                    }
                }
            }
        }
    }
    let mut scenes = 0;
    let mut distances = 0;
    let mut fog_count = 0;
    let mut missing = 0;
    let mut red = String::from("environment absent");
    let mut skies: BTreeMap<String, usize> = BTreeMap::new();
    recipe
        .scenes
        .sort_by_key(|s| index.group(key(&s.id).unwrap_or(0)));
    for s in &recipe.scenes {
        let id = key(&s.id)?;
        let redvale = s.name == "metadata/environmentsettings/gallows/1_5.env";
        if !clear_fog && (s.sky.is_empty() || !sky_resources) && (!s.terrain || distance == 0) {
            continue;
        }
        if !index.exists(id) {
            missing += 1;
            continue;
        }
        let result = (|| -> Result<()> {
            let source = Text::read(&index.asset(id)?)?;
            let mut env = parse_environment(&source.data)?;
            let existing = env
                .pointer("/area/player_environment_ao")
                .and_then(Value::as_str)
                .unwrap_or("");
            let mut sky = None;
            if sky_resources && !s.sky.is_empty() {
                if existing.eq_ignore_ascii_case(s.weather.as_deref().unwrap_or("")) {
                    match (&s.wrapped_id, &s.wrapped) {
                        (Some(target), Some(name)) if clones.get(&key(target)?) == Some(&true) => {
                            sky = Some(name.clone())
                        }
                        (None, None) => sky = Some(format!("metadata/poe2tpcskies/{}.ao", s.sky)),
                        _ => {}
                    }
                } else {
                    warnings.push(format!(
                        "{} uses a different local weather attachment",
                        s.name
                    ));
                }
            }
            let native = env.pointer("/camera/far_plane").and_then(Value::as_f64);
            let (extended, far) = configure(
                &mut env,
                if s.terrain { distance } else { 0 },
                sky.as_deref(),
                s.inherited_terrain,
            )?;
            if clear_fog {
                clear_environment_fog(&mut env)?;
                fog_count += 1;
            }
            if extended || sky.is_some() || clear_fog {
                let bytes = source.encode(&serde_json::to_string_pretty(&env)?);
                out.add(id, &bytes);
                scenes += 1;
                if extended {
                    distances += 1;
                }
                if sky.is_some() {
                    *skies.entry(s.sky.clone()).or_default() += 1;
                }
            }
            if redvale {
                red = format!(
                    "sky {}, terrain {} -> {} (requested {})",
                    if sky.is_some() {
                        s.sky.as_str()
                    } else {
                        "original"
                    },
                    native.map_or("absent".into(), |v| v.to_string()),
                    far.map_or("absent".into(), |v| v.to_string()),
                    distance
                );
            }
            Ok(())
        })();
        if let Err(e) = result {
            if redvale {
                red = e.to_string();
            }
            warnings.push(format!("{}: {e}", s.name));
        }
    }
    let mut decorated = false;
    if decoration > 0 {
        let id = key(&recipe.decoration.id)?;
        let result = (|| -> Result<()> {
            let bytes = index.asset(id)?;
            if digest(&bytes) != recipe.decoration.sha256 {
                return Err("Local decoration template differs".into());
            }
            let text = Text::read(&bytes)?;
            let variant = ["", "2", "3", "4", "5", "Max"][usize::from(decoration)];
            let def=format!("version 3\r\nextends \"Metadata/MiscellaneousObjects/Doodad_Distant_{variant}\"\r\n");
            out.add(id, &text.encode(&def));
            decorated = true;
            Ok(())
        })();
        if let Err(e) = result {
            warnings.push(e.to_string());
        }
    }
    let mut extended_props = 0;
    if decoration > 0 {
        let tiles = [0, 2, 3, 4, 5, 15][usize::from(decoration)];
        for prop in &recipe.props {
            let result = (|| -> Result<()> {
                let id = key(&prop.id)?;
                let bytes = index.asset(id)?;
                if digest(&bytes) != prop.sha256 {
                    return Err("Installed prop differs from the tested template".into());
                }
                if let Some(data) = extend_prop(&bytes, tiles)? {
                    out.add(id, &data);
                    extended_props += 1;
                }
                Ok(())
            })();
            if let Err(e) = result {
                warnings.push(format!("{}: {e}", prop.name));
            }
        }
    }
    if distances == 0
        && skies.is_empty()
        && !decorated
        && extended_props == 0
        && fog_count == 0
        && !camera_changed
    {
        return Err(format!(
            "No compatible scenery assets. Red Vale: {red}. {}",
            warnings.join(" | ")
        )
        .into());
    }
    let header = index.header;
    let catalog = index.overlay(&out.offsets, out.contents.len())?;
    emit(&out.contents, &header, bundle_out)?;
    emit(&catalog, &header, index_out)?;
    println!("Area skies: {} environments. Terrain: {distances} extended. Decorations: {}. Red Vale: {red}.",
        skies.values().sum::<usize>(),if decorated{decoration.to_string()}else{"original".into()});
    println!("Map records written: {scenes}. Local map definitions absent: {missing}. Sky themes: {skies:?}.");
    println!("Additional scenery templates extended: {extended_props}.");
    println!(
        "Fog removal: {fog_count} environment definitions and {} screen weather layers.",
        cleared_weather.len()
    );
    for w in warnings {
        println!("Scenery note: {w}");
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn prop_activation_keeps_native_events_and_never_shortens_distance() {
        let existing = b"client\n{\n BaseEvents\n {\n  post_generation = { SetExtraTileActivationDistance( 5, 0 ); }\n }\n}";
        let edited = extend_prop(existing, 15).unwrap().unwrap();
        assert_eq!(
            String::from_utf8(edited).unwrap(),
            std::str::from_utf8(existing)
                .unwrap()
                .replace("( 5,", "( 15,")
        );
        assert!(extend_prop(existing, 2).unwrap().is_none());
        let stock =
            "version 3\nBaseEvents\n{\n no_serialise = true\n}\nclient\n{\n Render\n {\n }\n}";
        let bytes = Text {
            data: String::new(),
            wide: true,
            bom: true,
        }
        .encode(stock);
        let new = extend_prop(&bytes, 15).unwrap().unwrap();
        let text = Text::read(&new).unwrap();
        assert!(text.wide && text.bom);
        let (common, client) = text.data.split_once("client").unwrap();
        assert_eq!(common, stock.split_once("client").unwrap().0);
        assert!(client.contains("post_generation = { SetExtraTileActivationDistance( 15, 0 ); }"));
        assert!(client.ends_with(" Render\n {\n }\n}"));
        assert!(extend_prop(&new, 15).unwrap().is_none());
    }
    #[test]
    fn stock_trailing_commas_preserve_literal_punctuation() {
        let value =
            parse_environment(r#"{"music":"line,} with \"quotes\"","array":[2, ],}"#).unwrap();
        assert_eq!(value["music"], "line,} with \"quotes\"");
        assert_eq!(value["array"], json!([2]));
    }
    #[test]
    fn fog_removal_preserves_other_weather_and_the_sky() {
        let mut data = json!({"fog":{"exp_fog_is_enabled":true,"linear_fog_colour":[1,2,3]},"screenspace_fog":{"ssf_color_alpha":0.5},"area":{"wind":8}});
        clear_environment_fog(&mut data).unwrap();
        assert_eq!(data["fog"]["exp_fog_is_enabled"], false);
        assert_eq!(data["screenspace_fog"]["ssf_color_alpha"], 0.0);
        assert_eq!(data["fog"]["linear_fog_colour"], json!([1, 2, 3]));
        assert_eq!(data["area"]["wind"], 8);
        let ao=b"version 3\nclient\n{\n AnimatedRender\n { RenderPasses = '{\"note\":\"}\"}' }\n FixedMesh\n { fixed_mesh = \"Art/Models/Effects/enviro_effects/Fogs/screenSpaceWeatherEffect.fmt\" }\n}\nAttachedAnimatedObject\n{\n attached_object = \"<root> rain.ao\"\n}\n";
        let stripped = strip_weather_fog(ao).unwrap();
        let clone = String::from_utf8(weather_clone(&stripped, "alpine").unwrap()).unwrap();
        assert!(!clone.contains("FixedMesh"));
        assert!(clone.contains("rain.ao"));
        assert!(clone.contains("alpine.ao"));
    }
    #[test]
    fn inherited_camera_only_changes_at_a_tested_distance() {
        for distance in [0, 1200, 3399] {
            let mut view = json!({"camera": {"exposure": 1}});
            assert!(!configure(&mut view, distance, None, true).unwrap().0);
            assert!(view.pointer("/camera/far_plane").is_none());
        }
        for distance in [3400, 9900, 19800] {
            let mut view = json!({"camera": {"near_plane": 200}});
            let result = configure(&mut view, distance, None, true).unwrap();
            assert_eq!(result, (true, Some(f64::from(distance))));
            assert_eq!(
                view["camera"],
                json!({"near_plane": 200, "far_plane": distance})
            );
        }
        let mut newer = json!({"camera": {"far_plane": 26000}});
        assert!(!configure(&mut newer, 19800, None, true).unwrap().0);
        let mut native_zoom = json!({"camera": {"far_plane_zoomed": 25000}});
        assert!(!configure(&mut native_zoom, 19800, None, true).unwrap().0);
        assert!(native_zoom.pointer("/camera/far_plane").is_none());
        let mut partial = json!({"camera": {"exposure": 2}});
        assert!(!configure(&mut partial, 19800, None, false).unwrap().0);
        assert!(partial.pointer("/camera/far_plane").is_none());
    }
    #[test]
    fn indoor_and_long_authored_distances_are_preserved() {
        let mut phase = json!({"camera":{"far_plane_zoomed":9000}});
        assert!(configure(&mut phase, 19800, None, false).unwrap().0);
        assert_eq!(phase, json!({"camera":{"far_plane_zoomed":19800}}));
        let mut data = json!({"camera":{"far_plane":25000,"far_plane_zoomed":3000},"area":{"wind_speed":1},"unrelated":[1,2,3]});
        let (changed, far) = configure(&mut data, 19800, None, false).unwrap();
        assert!(changed);
        assert_eq!(far, Some(25000.0));
        assert_eq!(data["camera"]["far_plane_zoomed"], 19800);
        assert_eq!(data["area"], json!({"wind_speed":1}));
        assert_eq!(data["unrelated"], json!([1, 2, 3]));
    }
    #[test]
    fn assigning_sky_keeps_native_audio_and_weather_content() {
        let mut data = json!({"audio":{"audio_environment_ao":"stock.ao"},"area":{"wind":2}});
        configure(&mut data, 0, Some("clouds.ao"), false).unwrap();
        assert_eq!(data["audio"]["audio_environment_ao"], "stock.ao");
        assert_eq!(data["area"]["wind"], 2);
        let s=b"version 3\r\nAttachedAnimatedObject\r\n{\r\n attached_object = \"rain\"\r\n}\r\nclient\r\n{\r\n}\r\n";
        let clone = String::from_utf8(weather_clone(s, "alpine").unwrap()).unwrap();
        assert_eq!(clone.matches("AttachedAnimatedObject").count(), 1);
        assert!(clone.contains("\"rain\""));
        assert!(clone.contains("alpine.ao"));
    }
}
