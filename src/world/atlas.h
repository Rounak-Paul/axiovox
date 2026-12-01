#pragma once
#include "scene.h"
#include "core/jobs.h"
/** Texels per cube-face edge of the application's far-field maps. */
#define AX_ATLAS_SIZE 256u
/** Texels around each face that repeat the neighboring faces' surface, so filtered samples stay seamless. */
#define AX_ATLAS_MARGIN 8u
/** Mip levels per face; the margin still covers one texel at the coarsest level. */
#define AX_ATLAS_LEVELS 4u
#define AX_ATLAS_FACES 6u
/** Bodies beyond this count, in scene order, keep per-vertex appearance at every distance. */
#define AX_ATLAS_MAX_BODIES 16u
/** Far-field surface appearance as six cube faces per body, so distant terrain shades per pixel at any mesh resolution.
 * Face f looks along axis f/2, negative for even f; its U and V follow the next two axes cyclically.
 * Texels are packed by level, then layer (body*6+face), then row. color holds albedo with signed elevation in alpha,
 * encoded as 0.5+0.5*sign(h)*sqrt(|h|/relief); normal holds the planet-space unit normal mapped to 0..1.
 */
typedef struct {
    AxPlanetDesc bodies[AX_ATLAS_MAX_BODIES];
    uint32_t *color,*normal;
    uint32_t size;
    size_t count;
} AxAtlas;
typedef struct AxAtlasTask AxAtlasTask;
/** Keeps an atlas matching a scene's body descriptions. Edits are far smaller than a texel and do not rebake. */
typedef struct {
    AxAtlas atlas;
    /** Bodies whose bake failed, without texels; they are not retried. */
    AxAtlas rejected;
    AxAtlasTask *task;
} AxAtlasBuilder;
/** Returns the texel offset of a mip level; passing AX_ATLAS_LEVELS gives the total texel count per map. */
size_t ax_atlas_level_offset(uint32_t size,size_t bodies,uint32_t level);
/** Advances baking without blocking; owner thread only. A NULL pool bakes synchronously.
 * @param size Face edge in texels: a multiple of 32, 32..4096.
 * @param changed Set when builder->atlas was replaced: emptied because bodies changed, or filled by a finished bake.
 * @return False once per failed bake; that body set is not retried.
 */
bool ax_atlas_builder_update(AxAtlasBuilder *builder,const AxScene *scene,uint32_t size,AxJobs *jobs,bool *changed);
/** Drains accepted work and releases the atlas. jobs must be the pool used by update. Accepts NULL/zero state. */
void ax_atlas_builder_destroy(AxAtlasBuilder *builder,AxJobs *jobs);
