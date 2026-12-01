#include "atlas.h"
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
/** Rows baked per job: short enough to share workers with terrain streaming, and aligned to every mip level. */
#define TILE_ROWS 32u
_Static_assert(TILE_ROWS%(1u<<(AX_ATLAS_LEVELS-1))==0,"Each tile must own whole rows at every mip level");
typedef struct { AxAtlasTask *task; uint32_t layer,row; } Tile;
struct AxAtlasTask {
    AxScene snapshot;
    AxAtlas atlas;
    Tile *tiles;
    size_t count,submitted;
    atomic_size_t completed;
    atomic_bool success;
    bool abandoned;
};
size_t ax_atlas_level_offset(uint32_t size,size_t bodies,uint32_t level)
{
    size_t offset=0;
    for (uint32_t l=0;l<level;++l) offset+=bodies*AX_ATLAS_FACES*(size_t)(size>>l)*(size>>l);
    return offset;
}
/** Releases atlas texels and returns it to the empty state. */
static void clear_atlas(AxAtlas *atlas)
{
    free(atlas->color); free(atlas->normal); *atlas=(AxAtlas){0};
}
/** Compares every description field that shapes baked appearance, avoiding struct padding. */
static bool same_body(const AxPlanetDesc *a,const AxPlanetDesc *b)
{
    return a->id==b->id && a->seed==b->seed && a->radius==b->radius && a->terrain_height==b->terrain_height &&
        a->terrain_frequency==b->terrain_frequency && a->surface_material==b->surface_material && a->terrain_kind==b->terrain_kind &&
        a->cave_depth==b->cave_depth && !memcmp(a->center,b->center,sizeof(a->center));
}
/** Reports whether an atlas already describes the scene's leading bodies at the requested size. */
static bool matches(const AxAtlas *atlas,const AxScene *scene,uint32_t size)
{
    size_t count=scene->count<AX_ATLAS_MAX_BODIES ? scene->count : AX_ATLAS_MAX_BODIES;
    if (atlas->count!=count || atlas->size!=size) return false;
    for (size_t i=0;i<count;++i) if (!same_body(&atlas->bodies[i],ax_planet_description(scene->planets[i]))) return false;
    return true;
}
/** Places one face texel on the body's surface; coordinates outside the face continue onto its neighbors. */
static void surface_point(const AxPlanet *planet,uint32_t size,uint32_t face,int column,int row,double point[3],double *elevation)
{
    uint32_t axis=face/2;
    double direction[3],inner=size-2.0*AX_ATLAS_MARGIN;
    direction[axis]=(face&1) ? 1 : -1;
    direction[(axis+1)%3]=(column+0.5-AX_ATLAS_MARGIN)/inner*2-1;
    direction[(axis+2)%3]=(row+0.5-AX_ATLAS_MARGIN)/inner*2-1;
    double length=hypot(hypot(direction[0],direction[1]),direction[2]),radius=ax_planet_description(planet)->radius;
    for (size_t k=0;k<3;++k) point[k]=direction[k]/length*radius;
    *elevation=ax_planet_terrain_height(planet,point);
    for (size_t k=0;k<3;++k) point[k]*=(radius+*elevation)/radius;
}
/** Packs four channels in R,G,B,A byte order for little-endian hosts. */
static uint32_t pack(const double channel[4])
{
    uint32_t result=0;
    for (unsigned k=0;k<4;++k) result|=(uint32_t)lround(fmax(0,fmin(255,channel[k])))<<(8*k);
    return result;
}
/** Box-filters one tile's rows from the level above; normals are renormalized after averaging. */
static void filter_tile(const AxAtlas *atlas,const Tile *tile,uint32_t level)
{
    uint32_t side=atlas->size>>level,rows=TILE_ROWS>>level,first=tile->row>>level;
    size_t from=ax_atlas_level_offset(atlas->size,atlas->count,level-1)+(size_t)tile->layer*side*side*4;
    size_t to=ax_atlas_level_offset(atlas->size,atlas->count,level)+(size_t)tile->layer*side*side;
    for (uint32_t y=first;y<first+rows;++y) for (uint32_t x=0;x<side;++x) {
        double color[4]={0},normal[4]={0};
        for (unsigned i=0;i<4;++i) {
            size_t source=from+(size_t)(y*2+i/2)*side*2+x*2+i%2;
            for (unsigned k=0;k<4;++k) {
                color[k]+=((atlas->color[source]>>(8*k))&255)*0.25;
                normal[k]+=((atlas->normal[source]>>(8*k))&255)*0.25;
            }
        }
        double v[3],length;
        for (size_t k=0;k<3;++k) v[k]=normal[k]/127.5-1;
        length=hypot(hypot(v[0],v[1]),v[2]);
        if (length>1e-6) for (size_t k=0;k<3;++k) normal[k]=(v[k]/length+1)*127.5;
        atlas->color[to+(size_t)y*side+x]=pack(color);
        atlas->normal[to+(size_t)y*side+x]=pack(normal);
    }
}
/** Samples one tile's heights with a one-texel apron, then derives normals, albedo and its mip rows. */
static void bake_tile(void *user)
{
    Tile *tile=user;
    AxAtlasTask *task=tile->task;
    AxAtlas *atlas=&task->atlas;
    uint32_t size=atlas->size,face=tile->layer%AX_ATLAS_FACES;
    const AxPlanet *planet=ax_scene_planet(&task->snapshot,atlas->bodies[tile->layer/AX_ATLAS_FACES].id);
    size_t width=(size_t)size+2,count=width*(TILE_ROWS+2);
    double (*points)[3]=malloc(count*sizeof(*points));
    double *elevations=malloc(count*sizeof(*elevations));
    bool ok=planet && points && elevations;
    for (size_t y=0;ok && y<TILE_ROWS+2;++y) for (size_t x=0;x<width;++x)
        surface_point(planet,size,face,(int)x-1,(int)(tile->row+y)-1,points[y*width+x],&elevations[y*width+x]);
    double relief=ok ? ax_planet_description(planet)->terrain_height : 0;
    for (size_t y=0;ok && y<TILE_ROWS;++y) for (size_t x=0;x<size;++x) {
        size_t at=(y+1)*width+x+1;
        double u[3],v[3],normal[3];
        for (size_t k=0;k<3;++k) { u[k]=points[at+1][k]-points[at-1][k]; v[k]=points[at+width][k]-points[at-width][k]; }
        for (size_t k=0;k<3;++k) normal[k]=u[(k+1)%3]*v[(k+2)%3]-u[(k+2)%3]*v[(k+1)%3];
        double length=hypot(hypot(normal[0],normal[1]),normal[2]);
        double outward=normal[0]*points[at][0]+normal[1]*points[at][1]+normal[2]*points[at][2];
        if (!(length>0)) { ok=false; break; }
        if (outward<0) length=-length;
        for (size_t k=0;k<3;++k) normal[k]/=length;
        AxPosition position;
        if (!ax_position_from_meters(&position,points[at])) { ok=false; break; }
        uint32_t albedo=ax_planet_surface_color(planet,&position,false,normal);
        double h=relief>0 ? fmax(-1,fmin(1,elevations[at]/relief)) : 0;
        double color[4]={albedo&255,(albedo>>8)&255,(albedo>>16)&255,(0.5+0.5*copysign(sqrt(fabs(h)),h))*255};
        double encoded[4]={(normal[0]+1)*127.5,(normal[1]+1)*127.5,(normal[2]+1)*127.5,255};
        size_t out=((size_t)tile->layer*size+tile->row+y)*size+x;
        atlas->color[out]=pack(color);
        atlas->normal[out]=pack(encoded);
    }
    for (uint32_t level=1;ok && level<AX_ATLAS_LEVELS;++level) filter_tile(atlas,tile,level);
    if (!ok) atomic_store_explicit(&task->success,false,memory_order_relaxed);
    free(points); free(elevations);
    atomic_fetch_add_explicit(&task->completed,1,memory_order_release);
}
/** Releases a task and any texels it still owns; no job may reference it. */
static void destroy_task(AxAtlasTask *task)
{
    if (!task) return;
    clear_atlas(&task->atlas); ax_scene_destroy(&task->snapshot); free(task->tiles); free(task);
}
/** Snapshots the scene and allocates the destination maps and tile list. */
static AxAtlasTask *new_task(const AxScene *scene,uint32_t size)
{
    AxAtlasTask *task=calloc(1,sizeof(*task));
    if (!task) return NULL;
    atomic_init(&task->completed,0); atomic_init(&task->success,true);
    AxAtlas *atlas=&task->atlas;
    atlas->size=size;
    atlas->count=scene->count<AX_ATLAS_MAX_BODIES ? scene->count : AX_ATLAS_MAX_BODIES;
    for (size_t i=0;i<atlas->count;++i) atlas->bodies[i]=*ax_planet_description(scene->planets[i]);
    size_t texels=ax_atlas_level_offset(size,atlas->count,AX_ATLAS_LEVELS);
    task->count=atlas->count*AX_ATLAS_FACES*(size/TILE_ROWS);
    atlas->color=malloc(texels*sizeof(*atlas->color)); atlas->normal=malloc(texels*sizeof(*atlas->normal));
    task->tiles=malloc(task->count*sizeof(*task->tiles));
    if (!atlas->color || !atlas->normal || !task->tiles || !ax_scene_clone(scene,&task->snapshot)) { destroy_task(task); return NULL; }
    for (size_t i=0;i<task->count;++i)
        task->tiles[i]=(Tile){task,(uint32_t)(i/(size/TILE_ROWS)),(uint32_t)(i%(size/TILE_ROWS))*TILE_ROWS};
    return task;
}
/** Remembers the bodies of a failed bake. */
static void reject(AxAtlas *rejected,const AxScene *scene,uint32_t size)
{
    *rejected=(AxAtlas){.size=size,.count=scene->count<AX_ATLAS_MAX_BODIES ? scene->count : AX_ATLAS_MAX_BODIES};
    for (size_t i=0;i<rejected->count;++i) rejected->bodies[i]=*ax_planet_description(scene->planets[i]);
}
/** Keeps at most half the workers baking, leaving the rest for terrain streaming. */
static void pump(AxAtlasTask *task,AxJobs *jobs)
{
    size_t limit=jobs ? ax_jobs_worker_count(jobs)/2 : 0;
    if (!limit) limit=1;
    while (task->submitted<task->count) {
        Tile *tile=&task->tiles[task->submitted];
        if (jobs) {
            if (task->submitted-atomic_load_explicit(&task->completed,memory_order_acquire)>=limit || !ax_jobs_submit(jobs,bake_tile,tile)) break;
        } else bake_tile(tile);
        ++task->submitted;
    }
}
bool ax_atlas_builder_update(AxAtlasBuilder *builder,const AxScene *scene,uint32_t size,AxJobs *jobs,bool *changed)
{
    if (changed) *changed=false;
    if (!builder || !scene || !changed || size<TILE_ROWS || size>4096 || size%TILE_ROWS) return false;
    AxAtlasTask *task=builder->task;
    if (task && (task->abandoned || !matches(&task->atlas,scene,size))) {
        task->abandoned=true;
        if (atomic_load_explicit(&task->completed,memory_order_acquire)<task->submitted) return true;
        destroy_task(task); builder->task=task=NULL;
    }
    if (!task) {
        if (matches(&builder->atlas,scene,size)) return true;
        if (builder->atlas.count) { clear_atlas(&builder->atlas); *changed=true; }
        if (!scene->count || matches(&builder->rejected,scene,size)) return true;
        builder->task=task=new_task(scene,size);
        if (!task) { reject(&builder->rejected,scene,size); return false; }
    }
    pump(task,jobs);
    if (atomic_load_explicit(&task->completed,memory_order_acquire)<task->count) return true;
    bool success=atomic_load_explicit(&task->success,memory_order_relaxed);
    if (success) {
        clear_atlas(&builder->atlas);
        builder->atlas=task->atlas; task->atlas=(AxAtlas){0}; *changed=true;
    } else reject(&builder->rejected,scene,size);
    destroy_task(task); builder->task=NULL;
    return success;
}
void ax_atlas_builder_destroy(AxAtlasBuilder *builder,AxJobs *jobs)
{
    if (!builder) return;
    if (builder->task && jobs) ax_jobs_wait(jobs);
    destroy_task(builder->task); clear_atlas(&builder->atlas); *builder=(AxAtlasBuilder){0};
}
