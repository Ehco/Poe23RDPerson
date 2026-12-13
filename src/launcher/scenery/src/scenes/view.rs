//! Optional Steam 1.0.0 scene controls. All inputs are numbers, never user-supplied script.
use super::{digest, section, Index, Overlay, Recipe, Result, Text};
use std::ffi::OsString;

#[derive(Clone, Copy)]
pub struct View {
    tilt: u8,
    heading: i16,
    zoom: u8,
    pub skies: bool,
    orbit: bool,
    pub(super) reticle: bool,
}

impl View {
    pub fn enabled(self) -> bool {
        self.tilt != 0
    }

    pub fn parse(args: &[OsString]) -> Result<Self> {
        let reticle = args.len() == 5 && args[4] == "orbit-reticle";
        let orbit = reticle || (args.len() == 5 && args[4] == "orbit");
        let fields = if orbit { &args[..4] } else { args };
        let [tilt, heading, zoom, skies] = fields else {
            return Err("Expected tilt, heading, zoom and skies".into());
        };
        let view = Self {
            tilt: tilt.to_string_lossy().parse()?,
            heading: heading.to_string_lossy().parse()?,
            zoom: zoom.to_string_lossy().parse()?,
            orbit,
            reticle,
            skies: match skies.to_str() {
                Some("0") => false,
                Some("1") => true,
                _ => return Err("Invalid sky option".into()),
            },
        };
        let tilt_ok = if orbit {
            (7..=58).contains(&view.tilt)
        } else {
            view.tilt <= 26
        };
        let max_zoom = if orbit { 165 } else { 100 };
        if !tilt_ok
            || !(-180..=180).contains(&view.heading)
            || !(10..=max_zoom).contains(&view.zoom)
            || (view.tilt == 0 && (view.heading != 0 || view.zoom != 100 || view.orbit))
        {
            return Err("Invalid camera settings".into());
        }
        Ok(view)
    }

    // The game's eye vector has equal negative X and Y components. Tilt about the
    // horizontal right axis first, then turn the result around world Z. Express
    // that rotation in the scene node's Y-X-Z order to keep the horizon level.
    fn angles(self) -> [f64; 3] {
        let (st, ct) = f64::from(self.tilt).to_radians().sin_cos();
        let (sy, cy) = f64::from(self.heading).to_radians().sin_cos();
        let s = st * std::f64::consts::FRAC_1_SQRT_2;
        let (a, b) = ((1.0 + ct) / 2.0, (ct - 1.0) / 2.0);
        [
            ((cy - sy) * s).atan2(ct).to_degrees(),
            -((sy + cy) * s).asin().to_degrees(),
            (sy * a + cy * b).atan2(sy * b + cy * a).to_degrees(),
        ]
    }

    // The four local view inputs are independent. The heading source rotates
    // the native camera basis used by WASD. Rotation supplies pitch only.
    fn orbit_angles(self, zoom: f64) -> [f64; 3] {
        let heading = f64::from(self.heading).to_radians() + std::f64::consts::FRAC_PI_4;
        let (fy, fx) = heading.sin_cos();
        let base =
            (1610.75 * (0.3 + 0.7 * zoom)).atan2(std::f64::consts::SQRT_2 * (600.0 + 400.0 * zoom));
        let (s, c) = (base - f64::from(self.tilt).to_radians()).sin_cos();
        [
            (fx * s).atan2(c).to_degrees(),
            -(fy * s).asin().to_degrees(),
            (-fx * fy * (1.0 - c))
                .atan2(c + fx * fx * (1.0 - c))
                .to_degrees(),
        ]
    }

    fn orbit_block(self, zoom: f64) -> String {
        let [y, x, z] = self.orbit_angles(zoom);
        let h = self.heading;
        // Names, argument order and unique radii pair with SceneOrbit.Owned.
        // Pan starts neutral until the first local camera update.
        format!(
            r#"
    BaseAnimationEvents
    {{
        on_area_load_complete =
        {{
            if( game_object == GetLocalPlayer() )
            {{
                if( #this.poe2tpc_ready ) return;
                this.poe2tpc_ready = true;
                game_object.CreateCameraZoomNode( 4117.25, 4171.75, {zoom:.2}, tpczoom );
                game_object.CreateCameraLookAtNode( 4127.25, 4181.75, {h}, {h}, 0, tpcaxis );
                game_object.CreateCameraPanNode( 4137.25, 4191.75, 0.01, tpcpan, 0.0, false );
                game_object.CreateCameraRotationNode( 4147.25, 4201.75, {y:.6}, {x:.6}, {z:.6}, tpctilt );
            }}
        }}
    }}"#
        )
    }

    fn transform(self, bytes: &[u8]) -> Result<Vec<u8>> {
        let native = Text::read(bytes)?;
        let mut body = native.data.clone();
        let (start, pos) = section(&body, "client").ok_or("Missing character client section")?;
        if !body.starts_with("version 3")
            || section(&body[..start], "AnimationController").is_none()
            || section(&body[pos..], "BaseAnimationEvents").is_some()
            || (self.orbit && section(&body[pos..], "Functions").is_some())
            || body.contains("poe2tpc_view")
            || body.contains("tpcaxis")
        {
            return Err("Unexpected camera template layout".into());
        }
        let [y, x, z] = self.angles();
        let zoom = f64::from(self.zoom) / 100.0;
        // The client animation model is shared by local and remote characters.
        // Bind after the area is ready and affect only the local camera.
        let block = if self.orbit {
            self.orbit_block(zoom)
        } else {
            format!(
                r#"
    BaseAnimationEvents
    {{
        on_area_load_complete =
        {{
            if( game_object == GetLocalPlayer() )
            {{
                game_object.CreateCameraRotationNode( 5000.0, 5100.0, {y:.6}, {x:.6}, {z:.6}, poe2tpc_view );
                game_object.CreateCameraZoomNode( 5000.0, 5100.0, {zoom:.2}, poe2tpc_zoom );
            }}
        }}
    }}"#
            )
        };
        let newline = if body.contains("\r\n") { "\r\n" } else { "\n" };
        body.insert_str(pos, &block.replace('\n', newline));
        Ok(native.encode(&body))
    }

    pub(super) fn apply(self, recipe: &Recipe, index: &mut Index, out: &mut Overlay) -> Result<()> {
        if recipe.version.as_deref() != Some("1.0.0") {
            return Err("Expected the Steam 1.0.0 scene catalog".into());
        }
        if !self.enabled() {
            println!("Camera: original.");
            return Ok(());
        }
        let source = recipe.camera.as_ref().ok_or("Missing camera recipe")?;
        if source.name != "metadata/characters/character.ao" || source.id != "353bb2634b3caa9e" {
            return Err("Unknown character template".into());
        }
        let id = super::key(&source.id)?;
        let data = index.asset(id)?;
        if digest(&data) != source.sha256 {
            return Err("The character template differs from Steam 1.0.0".into());
        }
        out.add(id, &self.transform(&data)?);
        println!(
            "Camera: {}. Tilt {} deg, heading {} deg, zoom scale {}%.",
            if self.orbit {
                "WASD mouse orbit"
            } else {
                "fixed view"
            },
            self.tilt,
            self.heading,
            self.zoom
        );
        if self.reticle {
            super::pointer::apply(index, out)?;
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn parse(s: &str) -> Result<View> {
        View::parse(&s.split_whitespace().map(OsString::from).collect::<Vec<_>>())
    }

    #[test]
    fn bounds_and_original_view() {
        for args in [
            "0 0 100 0",
            "26 -180 10 0",
            "1 180 100 1",
            "20 15 50 0 orbit",
            "20 15 50 0 orbit-reticle",
            "7 -180 10 0 orbit",
            "58 180 165 1 orbit-reticle",
        ] {
            assert!(parse(args).is_ok(), "{args}");
        }
        for args in [
            "0 1 100 0",
            "0 0 99 1",
            "27 0 10 0",
            "1 181 100 1",
            "1 -181 100 1",
            "1 0 9 1",
            "1 0 101 1",
            "1 0 NaN 1",
            "1 0 11 2",
            "1 0 11",
            "1 0 11 1 0",
            "0 0 100 1 orbit",
            "6 0 10 1 orbit",
            "59 0 100 1 orbit",
            "22 0 166 1 orbit-reticle",
        ] {
            assert!(parse(args).is_err(), "{args}");
        }
    }

    #[test]
    fn authored_bytes_survive_and_no_second_handler_is_allowed() {
        let view = parse("26 0 20 1").unwrap();
        for wide in [true, false] {
            for bom in [true, false] {
                for eol in ["\r\n", "\n"] {
                    let original =
                        "version 3\nAnimationController\n{\n}\nclient\n{\n    Render { }\n}\n"
                            .replace('\n', eol);
                    let t = Text {
                        data: original.clone(),
                        wide,
                        bom,
                    };
                    let bytes = t.encode(&original);
                    let changed = view.transform(&bytes).unwrap();
                    let result = Text::read(&changed).unwrap();
                    assert_eq!((result.wide, result.bom), (wide, bom));
                    let at = section(&original, "client").unwrap().1;
                    assert!(result.data.starts_with(&original[..at]));
                    assert!(result.data.ends_with(&original[at..]));
                    assert_eq!(
                        result
                            .data
                            .matches("game_object == GetLocalPlayer()")
                            .count(),
                        1
                    );
                    assert_eq!(result.data.matches("CreateCameraRotationNode(").count(), 1);
                    assert!(result.data.contains("0.20, poe2tpc_zoom"));
                    assert!(view.transform(&changed).is_err());
                }
            }
        }
        assert!(view.transform(b"version 3\nclient {}").is_err());
        assert!(view
            .transform(b"version 3\nAnimationController {}")
            .is_err());
    }

    #[test]
    fn orbit_binds_to_the_local_camera_without_reading_player_facing() {
        let v = parse("26 0 20 1 orbit").unwrap();
        let original = b"version 3\nAnimationController {}\nclient {\n}\n";
        let result = String::from_utf8(v.transform(original).unwrap()).unwrap();
        assert_eq!(result.matches("game_object == GetLocalPlayer()").count(), 1);
        for channel in ["LookAt", "Zoom", "Pan", "Rotation"] {
            assert_eq!(
                result
                    .matches(&format!("CreateCamera{channel}Node("))
                    .count(),
                1
            );
        }
        assert!(!result.contains("GetOrientation"));
        assert!(!result.contains("Log("));
        assert!(!result.contains("Delay("));
        assert!(v.transform(result.as_bytes()).is_err());
    }

    #[test]
    fn orbit_starts_at_requested_pitch_for_every_heading_and_range() {
        // Apply the exact angles written to the template, including text
        // rounding, to the native camera's already rotated eye and right axis.
        for tilt in [7, 9, 14, 22, 32, 44, 58] {
            for heading in (-180..=180).step_by(5) {
                for zoom in [10, 35, 65, 100, 140, 165] {
                    let view = View {
                        tilt,
                        heading,
                        zoom,
                        skies: true,
                        orbit: true,
                        reticle: true,
                    };
                    let q = f64::from(zoom) / 100.0;
                    let [y, x, z] = view
                        .orbit_angles(q)
                        .map(|angle| ((angle * 1e6).round() / 1e6).to_radians());
                    let rotate = |[a, b, c]: [f64; 3]| {
                        let (a, b) = (a * z.cos() - b * z.sin(), a * z.sin() + b * z.cos());
                        let (b, c) = (b * x.cos() - c * x.sin(), b * x.sin() + c * x.cos());
                        [a * y.cos() + c * y.sin(), b, c * y.cos() - a * y.sin()]
                    };
                    let az = f64::from(heading).to_radians() + std::f64::consts::FRAC_PI_4;
                    let (fy, fx) = az.sin_cos();
                    let [rx, ry, rz] = rotate([fy, -fx, 0.0]);
                    assert!((rx - fy).abs() + (ry + fx).abs() + rz.abs() < 1e-7);
                    let flat = std::f64::consts::SQRT_2 * (600.0 + 400.0 * q);
                    let high = 1610.75 * (0.3 + 0.7 * q);
                    let [u, v, w] = rotate([fx * flat, fy * flat, high]);
                    let horizontal = u.hypot(v);
                    assert!((w.atan2(horizontal).to_degrees() - f64::from(tilt)).abs() < 2e-6);
                    assert!((u / horizontal - fx).abs() + (v / horizontal - fy).abs() < 1e-7);
                    assert!((horizontal.hypot(w) - flat.hypot(high)).abs() < 1e-8);
                }
            }
        }
    }

    #[test]
    fn eye_tilts_toward_horizon_without_roll_or_radius_change() {
        for tilt in 1..=26 {
            for heading in (-180..=180).step_by(5) {
                let view = View {
                    tilt,
                    heading,
                    zoom: 20,
                    skies: true,
                    orbit: false,
                    reticle: false,
                };
                let [y, x, z] = view.angles().map(f64::to_radians);
                let rotate = |[a, b, c]: [f64; 3]| {
                    let (a, b) = (a * z.cos() - b * z.sin(), a * z.sin() + b * z.cos());
                    let (b, c) = (b * x.cos() - c * x.sin(), b * x.sin() + c * x.cos());
                    [a * y.cos() + c * y.sin(), b, c * y.cos() - a * y.sin()]
                };
                let [rx, ry, rz] = rotate([1.0, -1.0, 0.0]);
                let h = f64::from(heading).to_radians();
                assert!(rz.abs() < 1e-9);
                assert!((rx - h.cos() - h.sin()).abs() < 1e-9);
                assert!((ry + h.cos() - h.sin()).abs() < 1e-9);
                for q in [0.0, 0.2, 0.5, 1.0] {
                    let a: f64 = 600.0 + 400.0 * q;
                    let b: f64 = 1610.75 * (0.3 + 0.7 * q);
                    let [u, v, w] = rotate([-a, -a, -b]);
                    let pitch = (-w).atan2(u.hypot(v)).to_degrees();
                    assert!(
                        (pitch + f64::from(tilt) - b.atan2(a.hypot(a)).to_degrees()).abs() < 1e-8
                    );
                    assert!(pitch > 0.0);
                    assert!((u.hypot(v).hypot(w) - a.hypot(a).hypot(b)).abs() < 1e-8);
                }
            }
        }
    }
}
