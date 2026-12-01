#include "world/atlas.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(condition) do { if (!(condition)) { fprintf(stderr,"Failed at line %d: %s\n",__LINE__,#condition); goto cleanup; } } while (0)
#define SIZE 64u
/** Runs a builder until it publishes a filled atlas. */
static bool bake(AxAtlasBuilder *builder,const AxScene *scene,AxJobs *jobs)
{
    bool changed=false;
    do {
        if (!ax_atlas_builder_update(builder,scene,SIZE,jobs,&changed)) return false;
        if (jobs) ax_jobs_wait(jobs);
    } while (builder->task);
    return builder->atlas.count==scene->count;
}
/** Decodes one texel's signed elevation in meters. */
static double elevation(const AxAtlas *atlas,size_t texel,double relief)
{
    double s=(atlas->color[texel]>>24)/255.0*2-1;
    return s*fabs(s)*relief;
}
/** Verifies baked content, mip chains, worker determinism and invalidation. */
int main(void)
{
    int status=EXIT_FAILURE;
    AxScene scene={0};
    AxAtlasBuilder serial={0},parallel={0};
    AxJobs *jobs=ax_jobs_create(4);
    bool changed=false;
    AxPlanetDesc desc={.id=1,.seed=42,.radius=1000000,.terrain_height=10000,.terrain_frequency=0.005,.terrain_kind=AX_TERRAIN_CONTINENTAL};
    ax_scene_init(&scene,NULL);
    CHECK(jobs && ax_scene_add_planet(&scene,&desc));
    CHECK(!ax_atlas_builder_update(&serial,&scene,SIZE+1,NULL,&changed));
    CHECK(bake(&serial,&scene,NULL) && bake(&parallel,&scene,jobs));
    const AxAtlas *atlas=&serial.atlas;
    size_t texels=ax_atlas_level_offset(SIZE,1,AX_ATLAS_LEVELS);
    CHECK(!memcmp(atlas->color,parallel.atlas.color,texels*sizeof(*atlas->color)));
    CHECK(!memcmp(atlas->normal,parallel.atlas.normal,texels*sizeof(*atlas->normal)));
    for (uint32_t face=0;face<AX_ATLAS_FACES;++face) for (uint32_t y=0;y<SIZE;y+=7) for (uint32_t x=0;x<SIZE;x+=7) {
        uint32_t axis=face/2;
        double direction[3],point[3],normal[3],outward=0,length;
        direction[axis]=(face&1) ? 1 : -1;
        direction[(axis+1)%3]=(x+0.5-AX_ATLAS_MARGIN)/(SIZE-2.0*AX_ATLAS_MARGIN)*2-1;
        direction[(axis+2)%3]=(y+0.5-AX_ATLAS_MARGIN)/(SIZE-2.0*AX_ATLAS_MARGIN)*2-1;
        length=hypot(hypot(direction[0],direction[1]),direction[2]);
        for (size_t k=0;k<3;++k) point[k]=direction[k]/length*desc.radius;
        size_t texel=((size_t)face*SIZE+y)*SIZE+x;
        double expected=ax_planet_terrain_height(scene.planets[0],point);
        double step=2*sqrt(fabs(expected)*desc.terrain_height)*2/255+1;
        CHECK(fabs(elevation(atlas,texel,desc.terrain_height)-expected)<=step);
        for (size_t k=0;k<3;++k) { normal[k]=((atlas->normal[texel]>>(8*k))&255)/127.5-1; outward+=normal[k]*direction[k]/length; }
        CHECK(fabs(hypot(hypot(normal[0],normal[1]),normal[2])-1)<0.02 && outward>0);
    }
    for (uint32_t level=1;level<AX_ATLAS_LEVELS;++level) {
        uint32_t side=SIZE>>level;
        size_t from=ax_atlas_level_offset(SIZE,1,level-1),to=ax_atlas_level_offset(SIZE,1,level);
        for (size_t layer=0;layer<AX_ATLAS_FACES;++layer) for (uint32_t y=0;y<side;++y) for (uint32_t x=0;x<side;++x) {
            double sum=0;
            for (unsigned i=0;i<4;++i) sum+=atlas->color[from+(layer*side*2+y*2+i/2)*side*2+x*2+i%2]&255;
            CHECK(fabs((atlas->color[to+(layer*side+y)*side+x]&255)-sum/4)<=0.5);
        }
    }
    CHECK(ax_atlas_builder_update(&serial,&scene,SIZE,NULL,&changed) && !changed);
    AxVolumeEdit edit={.half_extent={4,4,4},.shape=AX_BRUSH_SPHERE,.material=AX_MATERIAL_BUILDING};
    CHECK(ax_position_from_meters(&edit.position,(double[3]){0,desc.radius,0}) && ax_scene_edit(&scene,1,&edit));
    CHECK(ax_atlas_builder_update(&serial,&scene,SIZE,NULL,&changed) && !changed);
    CHECK(ax_atlas_builder_update(&parallel,&scene,SIZE*2,jobs,&changed) && changed && !parallel.atlas.count && parallel.task);
    CHECK(ax_atlas_builder_update(&parallel,&scene,SIZE,jobs,&changed));
    CHECK(bake(&parallel,&scene,jobs) && parallel.atlas.size==SIZE);
    CHECK(!memcmp(atlas->color,parallel.atlas.color,texels*sizeof(*atlas->color)));
    AxPlanetDesc moon={.id=2,.seed=917,.center={1200000,0,0},.radius=270000,.terrain_height=2500,.terrain_frequency=0.001,.terrain_kind=AX_TERRAIN_CRATERED};
    CHECK(ax_scene_add_planet(&scene,&moon));
    CHECK(ax_atlas_builder_update(&parallel,&scene,SIZE,jobs,&changed) && changed && !parallel.atlas.count);
    status=EXIT_SUCCESS;
cleanup:
    ax_atlas_builder_destroy(&serial,NULL); ax_atlas_builder_destroy(&parallel,jobs);
    ax_jobs_destroy(jobs); ax_scene_destroy(&scene);
    return status;
}
