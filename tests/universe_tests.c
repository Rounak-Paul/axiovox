#include "world/universe.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(condition) do { if (!(condition)) { fprintf(stderr,"Failed at line %d: %s\n",__LINE__,#condition); goto cleanup; } } while (0)
/** Compares every generated field of two descriptions. */
static bool same(const AxPlanetDesc *a,const AxPlanetDesc *b)
{
    return a->id==b->id && a->seed==b->seed && a->radius==b->radius && a->terrain_height==b->terrain_height &&
        a->terrain_kind==b->terrain_kind && a->cave_depth==b->cave_depth && a->surface_gravity==b->surface_gravity &&
        !memcmp(a->center,b->center,sizeof(a->center));
}
/** Returns a deterministic unit direction for sample i. */
static void direction(unsigned i,double d[3])
{
    double y=1-2*(i+0.5)/512,angle=i*2.399963229728653,ring=sqrt(1-y*y);
    d[0]=ring*cos(angle); d[1]=y; d[2]=ring*sin(angle);
}
/** Verifies seeded system generation, scene admission, and the generated terrain's field contract. */
int main(void)
{
    int status=EXIT_FAILURE;
    AxPlanetDesc a[AX_UNIVERSE_MAX_BODIES],b[AX_UNIVERSE_MAX_BODIES];
    bool kinds[AX_TERRAIN_COUNT]={false};
    AxScene scene={0};
    CHECK(!ax_universe_system(1,0,NULL));
    for (uint64_t index=0;index<64;++index) {
        size_t count=ax_universe_system(42,index,a),again=ax_universe_system(42,index,b);
        CHECK(count>=3 && count<=AX_UNIVERSE_MAX_BODIES && count==again);
        for (size_t i=0;i<count;++i) {
            CHECK(same(&a[i],&b[i]) && a[i].id && a[i].radius>=200 && a[i].terrain_height<=a[i].radius*0.25);
            kinds[a[i].terrain_kind]=true;
            for (size_t j=0;j<i;++j) {
                double distance=hypot(hypot(a[i].center[0]-a[j].center[0],a[i].center[1]-a[j].center[1]),a[i].center[2]-a[j].center[2]);
                CHECK(a[i].id!=a[j].id && distance>a[i].radius+a[j].radius+a[i].terrain_height+a[j].terrain_height);
            }
        }
    }
    CHECK(kinds[AX_TERRAIN_VERDANT] && kinds[AX_TERRAIN_ARID] && kinds[AX_TERRAIN_FROZEN] && kinds[AX_TERRAIN_VOLCANIC] && kinds[AX_TERRAIN_LUNAR]);
    size_t first=ax_universe_system(42,5,a),other_system=ax_universe_system(42,6,b),other_seed=ax_universe_system(43,5,b);
    CHECK(first && other_system && other_seed && !same(&a[0],&b[0]));
    CHECK(ax_universe_system(42,UINT64_MAX,a)>=3);
    char name[AX_UNIVERSE_NAME_CAPACITY],repeat[AX_UNIVERSE_NAME_CAPACITY];
    ax_universe_name(a[0].id,name); ax_universe_name(a[0].id,repeat);
    CHECK(name[0] && !strcmp(name,repeat) && strlen(name)<AX_UNIVERSE_NAME_CAPACITY);
    ax_scene_init(&scene,NULL);
    CHECK(ax_universe_populate(&scene,42,3) && scene.count>=3 && !ax_universe_populate(&scene,42,4));
    for (size_t body=0;body<scene.count;++body) {
        const AxPlanet *planet=scene.planets[body];
        const AxPlanetDesc *d=ax_planet_description(planet);
        for (unsigned i=0;i<512;++i) {
            double u[3],p[3];
            direction(i,u);
            for (size_t k=0;k<3;++k) p[k]=u[k]*d->radius;
            double height=ax_planet_terrain_height(planet,p);
            CHECK(fabs(height)<=d->terrain_height);
            for (double depth=-d->radius*0.95;depth<=d->terrain_height;depth+=d->radius*0.19+7) {
                AxPosition position;
                for (size_t k=0;k<3;++k) p[k]=u[k]*(d->radius+depth);
                CHECK(ax_position_from_meters(&position,p));
                double field=ax_planet_sample_lod(planet,&position,false);
                CHECK(isfinite(field) && fabs(field-depth)<=d->terrain_height+1);
                field=ax_planet_sample(planet,&position,NULL);
                CHECK(isfinite(field));
                if (d->cave_depth>0 && depth<-d->cave_depth) CHECK(field<0);
            }
        }
        AxPosition origin;
        for (unsigned i=0;i<48;++i) {
            double u[3],p[3],extent=16*pow(2,i%6);
            direction(i*7,u);
            for (size_t k=0;k<3;++k) p[k]=u[k]*(d->radius+(i%3-1)*d->terrain_height*0.5)-extent/2;
            CHECK(ax_position_from_meters(&origin,p));
            double low,high;
            CHECK(ax_planet_density_bounds(planet,&origin,extent,true,&low,&high));
            for (unsigned s=0;s<64;++s) {
                double q[3]={p[0]+extent*((s&3)/3.0),p[1]+extent*(((s>>2)&3)/3.0),p[2]+extent*(((s>>4)&3)/3.0)};
                AxPosition position;
                CHECK(ax_position_from_meters(&position,q));
                double field=ax_planet_sample(planet,&position,NULL);
                CHECK(field>=low-1e-6 && field<=high+1e-6);
            }
        }
    }
    status=EXIT_SUCCESS;
cleanup:
    ax_scene_destroy(&scene);
    return status;
}
