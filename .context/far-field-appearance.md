# Far-field planet appearance

## Problem
From orbit, color/normals existed only at mesh vertices (10-30 km apart): triangular snow/rock
patches, arc-shaped coastlines. More leaves alone would be too expensive.

## Owners
- `world/atlas.{h,c}`: per body (first 4) six 1024^2 cube faces, RGBA8 albedo+signed sqrt elevation and
  normal, 4 mips, 8-texel margin for seamless filtering. Baked from the scene recipe on at most half the
  workers in 32-row tiles; rebakes only when body descriptions change (edits ignored). Stale bakes are
  abandoned and drained; failed body sets are not retried.
- `renderer/memory.c::ax_texture_upload`: staged texture-array upload (blocking).
- `world_renderer.c`: `ax_world_renderer_set_atlas` (bindings 7/8, placeholders when empty, survives
  device migration). `main.c::update_atlas` publishes builder changes.
- `shaders/world_atlas.glsl`: face mapping (must match `atlas.c::surface_point`) and blend weight,
  vertex -> map over distance 25..60 texels (Terra about 40-95 km, Luna 14-33 km).
- Water: far pixels take coastline and depth from map elevation, matched to the body by exact
  center+radius. Debug views keep mesh normals.
- `haze_color` (no stars/sun) is used for distance fog; `sky_color` adds celestial bodies.

## Measured (M3 Pro)
Bake 5.8 s for Terra+Luna with 8 workers (4 busy); vertex appearance until then, then a one-time swap.
About 128 MB CPU + 128 MB GPU. Upload stalls the render thread once (not timed).

## Open
- 15-80 km altitude: geometry silhouettes/facets remain (cells about distance/20). Needs a higher
  stream split factor (`stream.c::score_leaf`, 1.25), costing leaves and settle time.
- Pre-existing thin lines/pinholes at some LOD boundaries remain visible from orbit.
