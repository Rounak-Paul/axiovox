# Generated Astroneer-style worlds (supersedes Terra/Luna as the default scene)

User decisions: Astroneer-scale worlds (about 1-2.5 km radius, moons 220-620 m), stylized but smooth-shaded look (Astroneer is not faceted), dramatic surface + deep caves + biomes + surface props, seeded infinite star systems.
Older context files describing the 1,000 km Terra/Luna remain valid for the legacy recipes only.

## Owners
- `world/universe.{h,c}`: `ax_universe_system(seed,index,bodies)` deterministic system (3-6 planets of the four
  archetypes in rotation from a seeded start, 0-2 cratered moons each, shared plane, 40-55 km orbits).
  `ax_universe_populate`, `ax_universe_name`. Saves still store full descriptions + edits.
  Commands: `world.system <index>` (same universe), `world.universe <seed>` (system 0). Default seed 42.
- `world/archetype.c` (+ declarations in `terrain.h`): kinds VERDANT/ARID/FROZEN/VOLCANIC appended to
  `AxTerrainKind` (saved numbers stay valid). Per kind: 3 biomes blended by one low-frequency field, each a
  landform style (hills, mesa, spires, dunes, craters, cones, glacier, canyons) sized in meters, plus a palette.
  Height is evaluated at the direction's projection onto the sphere (altitude-independent; evaluating at the raw
  point made floating blobs). |height| <= 0.9 relief; overhang noise <= 0.08 relief within 20 m of the surface.
  Caves: shallow tunnels (4-110 m deep), deep tunnels and cellular caverns down to 0.9 cave_depth; solid core.
  `cave_depth` up to 0.7 radius for generated kinds (0.1 for legacy). Colors: biome ground/high, cliff strata,
  underground + core tint (`ax_archetype_color`).
- `scene.c`: generated kinds use archetype colors and surface materials.
- Shading is smooth everywhere (flat faceting was tried and rejected by the user: visible edges). Shadows use a
  12-tap rotated Vogel-disk PCF in `world.frag` so shadow-map texel stairs dither away.
- Atlas: `AX_ATLAS_SIZE` 256, `AX_ATLAS_MAX_BODIES` 16 (small worlds need far fewer texels).
- `main.c`: atmosphere height 0.35 radius for generated bodies; arrival search generalized; ocean only for the
  legacy continental kind (generated worlds are dry).

## Variety (data-driven)
Each of the five kinds (VERDANT, ARID, FROZEN, VOLCANIC, LUNAR) has a pool of 6 biomes (landform style + palette).
`ax_archetype_init` draws 3 per planet from the seed, plus a feature-size multiplier 0.75-1.4 and a +-10% color
tint, so same-kind planets differ. Moons are LUNAR (meter-scaled craters; the legacy CRATERED recipe is relative to
radius and made sub-meter spikes on small moons). Spires/cones use dome profiles: needle tips undersample at coarse
LOD and detach as floating fragments. Orbits are 40-55 km apart; moons sit on rings 3.2R/5.2R so bodies never overlap
(enforced by `universe_tests`).

## Validation
All 16 CTests pass (new: universe; stream gained a four-archetype seam test with caves, zero open edges).
ASan/UBSan universe/surface/scene/procedural pass. Renders: probe captures of all four archetypes at 2-6000 m.
Live app ran 20 s on `world.system 7` without errors.

## Not done / limits
- Surface props (rocks, plants, crystals): no instancing system yet.
- Only the loaded system exists; no travel between systems, no streaming of neighbors, fixed sun direction.
- Caves carve only on leaves of 2 m spacing (extent <=32 m), so entrances pop in near the camera.
- Thin spire tips can still leave small floating fragments; mesa canyons and strata are untuned art.
- Gameplay/camera speeds are unchanged and untuned for small worlds. Not reviewed by eye in live flight.
