#include "universe.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#define MIN_PLANETS 3u
#define MAX_PLANETS 6u
/** Deterministic stream of values derived from one starting identity. */
typedef struct { uint64_t state; } Stream;
/** Returns the next uniformly distributed double in [0,1). */
static double next(Stream *s)
{
    s->state=ax_noise_hash64(s->state+UINT64_C(0x9e3779b97f4a7c15));
    return (double)(s->state>>11)*0x1p-53;
}
/** Returns a value between low and high. */
static double between(Stream *s,double low,double high)
{
    return low+(high-low)*next(s);
}
/** Returns an identity that is nonzero and unique within the system, derived from seed, index and slot. */
static AxPlanetId identity(uint64_t seed,uint64_t index,size_t slot)
{
    uint64_t id=ax_noise_hash64(ax_noise_hash64(seed^UINT64_C(0xa0761d6478bd642f))+index*UINT64_C(0xe7037ed1a0b428db)+slot)>>1;
    return id ? id : 1;
}
/** Fills one planet's generated description. @param kind Archetype; sizes and gravity follow it. */
static void planet(Stream *s,AxPlanetDesc *d,AxTerrainKind kind)
{
    d->radius=floor(between(s,900,2400));
    d->terrain_kind=kind;
    d->terrain_height=floor(d->radius*between(s,0.07,0.12));
    d->terrain_frequency=0.01;
    d->cave_depth=floor(d->radius*between(s,0.45,0.6));
    d->surface_gravity=round(between(s,5,11)*10)/10;
}
/** Fills one moon's lunar description. */
static void moon(Stream *s,AxPlanetDesc *d)
{
    d->radius=floor(between(s,220,620));
    d->terrain_kind=AX_TERRAIN_LUNAR;
    d->terrain_height=floor(d->radius*between(s,0.08,0.14));
    d->terrain_frequency=0.01;
    d->cave_depth=floor(d->radius*between(s,0.3,0.45));
    d->surface_gravity=round(between(s,0.8,2.4)*10)/10;
}
size_t ax_universe_system(uint64_t seed,uint64_t index,AxPlanetDesc bodies[AX_UNIVERSE_MAX_BODIES])
{
    if (!bodies) return 0;
    Stream s={ax_noise_hash64(seed^ax_noise_hash64(index+1))};
    size_t planets=MIN_PLANETS+(size_t)(next(&s)*(MAX_PLANETS-MIN_PLANETS+1)),count=0;
    double orbit=between(&s,40000,55000);
    const AxTerrainKind kinds[]={AX_TERRAIN_VERDANT,AX_TERRAIN_ARID,AX_TERRAIN_FROZEN,AX_TERRAIN_VOLCANIC};
    size_t first=(size_t)(next(&s)*4);
    for (size_t i=0;i<planets;++i) {
        AxPlanetDesc *d=&bodies[count]; *d=(AxPlanetDesc){0};
        planet(&s,d,kinds[(first+i)%4]);
        d->seed=ax_noise_hash64(s.state);
        double angle=between(&s,0,6.283185307179586),lift=between(&s,-0.06,0.06);
        d->center[0]=cos(angle)*orbit; d->center[1]=orbit*lift; d->center[2]=sin(angle)*orbit;
        d->id=identity(seed,index,count);
        double center[3]={d->center[0],d->center[1],d->center[2]},radius=d->radius;
        ++count;
        size_t moons=(size_t)(next(&s)*2.4);
        for (size_t m=0;m<moons && count<AX_UNIVERSE_MAX_BODIES;++m) {
            AxPlanetDesc *c=&bodies[count]; *c=(AxPlanetDesc){0};
            moon(&s,c);
            c->seed=ax_noise_hash64(s.state);
            double around=between(&s,0,6.283185307179586),distance=radius*(3.2+2.0*(double)m+between(&s,0,0.3));
            c->center[0]=center[0]+cos(around)*distance; c->center[1]=center[1]+between(&s,-0.2,0.2)*distance; c->center[2]=center[2]+sin(around)*distance;
            c->id=identity(seed,index,count);
            ++count;
        }
        orbit+=between(&s,40000,55000);
    }
    return count;
}
void ax_universe_name(AxPlanetId id,char name[AX_UNIVERSE_NAME_CAPACITY])
{
    static const char *const onset[]={"Ka","Ve","Lu","Or","Zy","Mi","Tha","So","Ny","Bra","El","Qu","Dro","Fa","Ish","Ur"};
    static const char *const middle[]={"ra","lo","ni","the","ko","vu","sa","mi"};
    static const char *const ending[]={"n","s","x","th","ra","lis","nox","dor"};
    uint64_t h=ax_noise_hash64(id);
    snprintf(name,AX_UNIVERSE_NAME_CAPACITY,"%s%s%s %u",onset[h&15],middle[(h>>4)&7],ending[(h>>7)&7],(unsigned)((h>>10)%90+10));
}
bool ax_universe_populate(AxScene *scene,uint64_t seed,uint64_t index)
{
    if (!scene || scene->count) return false;
    AxPlanetDesc bodies[AX_UNIVERSE_MAX_BODIES];
    size_t count=ax_universe_system(seed,index,bodies);
    for (size_t i=0;i<count;++i) if (!ax_scene_add_planet(scene,&bodies[i])) { AxEvents *events=scene->events; ax_scene_destroy(scene); ax_scene_init(scene,events); return false; }
    return count>0;
}
