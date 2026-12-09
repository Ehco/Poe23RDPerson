# PoE2 palette pack

Six base skies plus seven recoloured variants = **13 game-ready skyboxes**, one per colour
category from the public area atlas, so every one of the 408 catalogued areas maps to a sky.

## Contents

- `art/` — native 4096×2048 PNGs: five bases from Poly Haven CC0 HDRIs (ACES-tonemapped,
  shadow-lifted per theme), Cemetery Vigil from the original ImageGen pilot art, and the
  7 variants re-derived from the new bases.
- `panoramas/` — 4096×2048 **BC7_UNORM_SRGB** DDS + 13-mip chains + streaming headers for
  all 13 (`tools/build_sky_panoramas.py` via the vendored DirectXTex `texconv`; each verified
  for format, mip count and wrap seam within ±1/255). BC1's 4-bit endpoints banded the smooth
  gradients the domes are made of; BC7 keeps them clean.
- `palette-assignments.csv` — category → sky, kind (base/variant), source base, Lab distance,
  area counts.
- `area-skybox.csv` — all 408 area names → category → skybox file.
- `palette-pack-guide.jpg` — labelled contact sheet of every sky.
- `build_pack.py` — regenerates art/, CSVs and the guide. Variants are a per-channel
  piecewise-linear curve that pins a base sky's shadow/midtone/light to the category's anchor
  ramp, so structure and seams survive the recolour.

## Base skies (6)

| Sky | Source |
|---|---|
| Red Vale, Dreadnought, Alpine, Coast, Night | Poly Haven CC0 HDRIs — `the_sky_is_on_fire`, `safari_sunset`, `horn-koppe_snow`, `kloppenheim_06_puresky`, `satara_night` — ACES-tonemapped to 4096×2048 |
| Cemetery Vigil | original ImageGen pilot art (`cemetery_vigil.png`, native 4096×2048) |

## Category → sky

| Category | Sky | Kind | Source base | Areas |
|---|---|---|---|---|
| Moss / olive | variant-moss-olive | variant | Dreadnought | 44 |
| Sand / ochre | variant-sand-ochre | variant | Dreadnought | 20 |
| Warm earth / sepia | variant-warm-earth-sepia | variant | Dreadnought | 76 |
| Crimson / umber | variant-crimson-umber | variant | Dreadnought | 24 |
| Ember / copper | variant-ember-copper | variant | Night | 20 |
| Charcoal / soot | cemetery-vigil | base | Cemetery Vigil | 66 |
| Midnight blue | night | base | Night | 38 |
| Storm blue / slate | alpine | base | Alpine | 21 |
| Lagoon / teal | variant-lagoon-teal | variant | Coast | 16 |
| Glacial blue | alpine | base | Alpine | 6 |
| Violet / plum | night | base | Night | 24 |
| Ash / silver | variant-ash-silver | variant | Red Vale | 29 |
| Reference only | (none — UI/technical rows) | — | — | 24 |

Direct matches are Lab-distance ≤ 16 between the base sky's measured midtone and the category
anchor; Lagoon, Ash and Crimson are forced variants from a same-family base (Coast, Red Vale,
Dreadnought) because the nearest-base rule would have tinted from the wrong family.

## Launcher wiring (done)

`tools/prepare_area_skies.mjs` now joins each weather attachment to the palette atlas
(`area-skybox.csv`: area-id -> category, category -> sky stem) and presets **every** game skybox
with one of the pack skies. Coverage: 256 weather attachments / 868 of 870 environment
definitions. Envs without their own weather piggyback on the nearest sibling's weather; true
orphans (login screens, encounters, light-variant hideouts, 345 of them) get a synthetic
`poe2tpc_base` weather carrying the red-vale base sky. Recipe hashes and
`qa/sky-area-coverage.json` were regenerated.

## Not done yet

- Glacial blue shares `alpine.png` with Storm blue / slate; a dedicated variant is trivial to
  add (`SRC['Glacial blue']='Alpine'` forces one).
