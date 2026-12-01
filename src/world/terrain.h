#pragma once
#include "math/noise.h"
#include <stdbool.h>
/** Generation identities are persisted; waves retain existing saved-world geometry. */
typedef enum {
    AX_TERRAIN_WAVES,AX_TERRAIN_CONTINENTAL,AX_TERRAIN_CRATERED,
    /** Generated archetypes appended after the legacy recipes, so saved kind numbers stay valid. */
    AX_TERRAIN_VERDANT,AX_TERRAIN_ARID,AX_TERRAIN_FROZEN,AX_TERRAIN_VOLCANIC,AX_TERRAIN_LUNAR,
    AX_TERRAIN_COUNT
} AxTerrainKind;
/** Biome regions blended across a generated planet. */
#define AX_TERRAIN_BIOMES 3
/** Biomes a planet family offers; each planet draws AX_TERRAIN_BIOMES of them by seed. */
#define AX_TERRAIN_BIOME_POOL 6
/** Immutable composed field settings, independent of scene ownership and render LOD. */
typedef struct {
    AxTerrainKind kind;
    AxNoise broad,landforms,detail,shape,strata;
    double radius,relief,frequency,cave_depth,phase[3];
    /** Generated kinds only: seeded biome choice, feature size multiplier and per-channel color tint. */
    uint8_t biome_pick[AX_TERRAIN_BIOMES];
    double feature_scale,tint[3];
} AxTerrain;
/** Surface climate and normalized valley/vegetation-cover masks, evaluated only when requested. */
typedef struct { double elevation,temperature,moisture,valley,cover,biome[AX_TERRAIN_BIOMES]; } AxTerrainClimate;
/** Reports whether a kind is one of the generated, Astroneer-style archetypes. */
bool ax_terrain_generated(AxTerrainKind kind);
/** Draws a generated planet's biomes, feature scale and tint from its seed. */
void ax_archetype_init(AxTerrain *terrain,uint64_t seed);
/** Returns signed meters of terrain relief toward a planet-local position, independent of its altitude, filling biome weights.
 * Bounded by 0.9 of the relief budget; the density adds at most 0.1 more through overhangs.
 */
double ax_archetype_height(const AxTerrain *terrain,const double position[3],AxTerrainClimate *climate);
/** Samples the generated kind's negative-inside solid field: height, overhangs, shallow tunnels, deep tunnels, caverns.
 * Caves never reach the core, and stay at least 4 m below the surface.
 */
double ax_archetype_density(const AxTerrain *terrain,const double position[3],bool caves,AxTerrainClimate *climate);
/** Writes the stylized surface color for a generated kind.
 * @param radial Distance from the planet center in meters. @param slope Dot product of the unit normal and local up.
 */
void ax_archetype_color(const AxTerrain *terrain,const AxTerrainClimate *climate,double radial,double slope,double rgb[3]);
/** Returns impact bowls, rims and central peaks in [-1,1] at an inverse-meter scale; used by cratered styles. */
double ax_terrain_craters(const AxTerrain *terrain,const double position[3],double scale);
/** Validates and initializes immutable recipe state; invalid controls leave terrain unchanged. */
bool ax_terrain_init(AxTerrain *terrain,AxTerrainKind kind,uint64_t seed,double radius,double relief,double frequency,double cave_depth);
/** Returns bounded radial displacement; position is planet-local meters. climate may be NULL. */
double ax_terrain_height(const AxTerrain *terrain,const double position[3],AxTerrainClimate *climate);
/** Samples negative-inside solid density.
 * @param caves Carves bounded subsurface channels; disable on lattices too coarse to resolve them.
 */
double ax_terrain_density(const AxTerrain *terrain,const double position[3],bool caves,AxTerrainClimate *climate);
