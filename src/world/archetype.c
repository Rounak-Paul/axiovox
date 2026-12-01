#include "terrain.h"
#include <math.h>
#include <stddef.h>
/** Landform families a biome can use. */
typedef enum { STYLE_HILLS, STYLE_MESA, STYLE_SPIRES, STYLE_DUNES, STYLE_CRATERS, STYLE_CONES, STYLE_GLACIER, STYLE_CANYONS,
               STYLE_MARIA, STYLE_HIGHLANDS, STYLE_PLAINS } Style;
/** Colors as RGB bytes: ground, high ground, and two cliff strata. */
typedef struct { uint8_t ground[3],high[3],strata[2][3]; } Palette;
/** One selectable biome: its landform and colors. */
typedef struct { Style style; Palette palette; } Biome;
/** A planet family: a pool of biomes, three of which each planet draws by seed, plus underground colors. */
typedef struct { Biome pool[AX_TERRAIN_BIOME_POOL]; uint8_t deep[3],core[3]; } Archetype;
#define RGB(r,g,b) {r,g,b}
#define B(style,g,h,a,b) {style,{g,h,{a,b}}}
/** One row per generated kind, in enum order after AX_TERRAIN_VERDANT. */
static const Archetype archetypes[]={
    {{B(STYLE_HILLS,RGB(0x6f,0xa2,0x4a),RGB(0xb9,0xc9,0x7a),RGB(0x9a,0x7b,0x57),RGB(0x7c,0x63,0x4a)),
      B(STYLE_MESA,RGB(0x7d,0x9a,0x5a),RGB(0xd9,0xe0,0xd0),RGB(0xa7,0x8d,0x6c),RGB(0x80,0x74,0x6a)),
      B(STYLE_CANYONS,RGB(0x8b,0x9a,0x4b),RGB(0xe5,0xc6,0x7b),RGB(0xb8,0x6f,0x4d),RGB(0x8e,0x58,0x45)),
      B(STYLE_PLAINS,RGB(0x88,0xb9,0x55),RGB(0xc8,0xdc,0x8a),RGB(0x9a,0x7b,0x57),RGB(0x7c,0x63,0x4a)),
      B(STYLE_SPIRES,RGB(0x6d,0x8c,0x6a),RGB(0xa9,0xb8,0xa0),RGB(0x8d,0x8d,0x86),RGB(0x6e,0x6e,0x68)),
      B(STYLE_CRATERS,RGB(0x4f,0x8f,0x7d),RGB(0xa6,0xd0,0xb4),RGB(0x8a,0x7d,0x63),RGB(0x6a,0x5f,0x4c))},
     RGB(0x6a,0x55,0x61),{0xff,0x9a,0x3c}},
    {{B(STYLE_DUNES,RGB(0xe0,0xb0,0x6c),RGB(0xf1,0xd8,0x9a),RGB(0xc9,0x83,0x4e),RGB(0xa5,0x62,0x3f)),
      B(STYLE_MESA,RGB(0xc8,0x6a,0x3f),RGB(0xe7,0x9f,0x62),RGB(0xe3,0xc0,0x7a),RGB(0x9e,0x4c,0x35)),
      B(STYLE_SPIRES,RGB(0xb4,0x8a,0x6a),RGB(0xe9,0xd0,0xb0),RGB(0xd0,0xa0,0x6e),RGB(0x8c,0x6a,0x52)),
      B(STYLE_CANYONS,RGB(0xa8,0x55,0x3a),RGB(0xd8,0x9a,0x60),RGB(0xc9,0x7a,0x4e),RGB(0x7a,0x3f,0x33)),
      B(STYLE_HILLS,RGB(0xcf,0xa0,0x70),RGB(0xec,0xd0,0x9a),RGB(0xb2,0x7a,0x50),RGB(0x8c,0x5f,0x45)),
      B(STYLE_CRATERS,RGB(0xe8,0xe0,0xcf),RGB(0xff,0xfa,0xf0),RGB(0xc9,0xb9,0xa0),RGB(0xa8,0x98,0x80))},
     RGB(0x7a,0x4a,0x44),{0xff,0xd0,0x4a}},
    {{B(STYLE_GLACIER,RGB(0xd9,0xeb,0xf2),RGB(0xff,0xff,0xff),RGB(0x9d,0xc9,0xe0),RGB(0x7a,0xa6,0xc8)),
      B(STYLE_SPIRES,RGB(0xa8,0xd8,0xef),RGB(0xe8,0xfb,0xff),RGB(0x6f,0xb5,0xdc),RGB(0x8e,0xd0,0xe8)),
      B(STYLE_HILLS,RGB(0x9c,0xa9,0xb8),RGB(0xf2,0xf6,0xfa),RGB(0x78,0x86,0x9c),RGB(0x5f,0x6c,0x84)),
      B(STYLE_CANYONS,RGB(0x8c,0xc4,0xe0),RGB(0xdf,0xf4,0xff),RGB(0x5a,0xa0,0xc8),RGB(0x3f,0x7f,0xb0)),
      B(STYLE_CRATERS,RGB(0xc0,0xd4,0xe0),RGB(0xf5,0xfa,0xfc),RGB(0x8a,0xa0,0xb8),RGB(0x6a,0x80,0x98)),
      B(STYLE_MESA,RGB(0xb8,0xcf,0xe0),RGB(0xf0,0xf8,0xff),RGB(0x9a,0xb4,0xcc),RGB(0x78,0x94,0xb0))},
     RGB(0x4a,0x5c,0x8a),{0x6c,0xf0,0xff}},
    {{B(STYLE_CRATERS,RGB(0x3a,0x34,0x36),RGB(0x6a,0x5e,0x5c),RGB(0x55,0x3c,0x3a),RGB(0x2c,0x28,0x2b)),
      B(STYLE_CONES,RGB(0x4a,0x3a,0x38),RGB(0xc4,0x5a,0x34),RGB(0x7a,0x32,0x28),RGB(0x35,0x2a,0x2a)),
      B(STYLE_MESA,RGB(0x2e,0x2d,0x33),RGB(0x5c,0x59,0x66),RGB(0x45,0x42,0x50),RGB(0x7d,0x4a,0x3a)),
      B(STYLE_CANYONS,RGB(0x2a,0x25,0x28),RGB(0xb8,0x48,0x1f),RGB(0x5a,0x2a,0x24),RGB(0x2a,0x1c,0x1e)),
      B(STYLE_HILLS,RGB(0x4a,0x44,0x46),RGB(0x7a,0x70,0x6c),RGB(0x5a,0x4a,0x46),RGB(0x3a,0x32,0x34)),
      B(STYLE_SPIRES,RGB(0x28,0x27,0x2d),RGB(0x55,0x52,0x5e),RGB(0x3c,0x3a,0x44),RGB(0x6a,0x44,0x38))},
     RGB(0x4a,0x1f,0x24),{0xff,0x4a,0x1a}},
    {{B(STYLE_HIGHLANDS,RGB(0xa8,0xa4,0x9e),RGB(0xd8,0xd4,0xcc),RGB(0x8a,0x86,0x82),RGB(0x70,0x6c,0x6a)),
      B(STYLE_MARIA,RGB(0x6e,0x6c,0x72),RGB(0x9a,0x98,0x9e),RGB(0x55,0x54,0x5a),RGB(0x44,0x43,0x48)),
      B(STYLE_CRATERS,RGB(0x96,0x90,0x86),RGB(0xc4,0xbc,0xae),RGB(0x7a,0x74,0x6c),RGB(0x5e,0x5a,0x56)),
      B(STYLE_HILLS,RGB(0xb0,0xac,0xa4),RGB(0xe0,0xdc,0xd2),RGB(0x8e,0x8a,0x84),RGB(0x76,0x72,0x6e)),
      B(STYLE_CANYONS,RGB(0x8a,0x86,0x80),RGB(0xb8,0xb2,0xa8),RGB(0x64,0x60,0x58),RGB(0x48,0x44,0x3f)),
      B(STYLE_MESA,RGB(0xa0,0x9a,0x90),RGB(0xcf,0xc8,0xbc),RGB(0x80,0x79,0x6f),RGB(0x62,0x5c,0x54))},
     RGB(0x52,0x4e,0x56),{0xff,0xe0,0x9a}},
};
#undef B
#undef RGB
/** Smooth 0-to-1 ramp between two thresholds; a falling ramp when a exceeds b. */
static double ramp(double a,double b,double x)
{
    double t=fmax(0,fmin(1,(x-a)/(b-a)));
    return t*t*(3-2*t);
}
/** Scaled octave field in [-1,1] with inverse-meter frequency. */
static double fbm(const AxNoise *n,const double p[3],double frequency,unsigned octaves)
{
    double q[3]={p[0]*frequency,p[1]*frequency,p[2]*frequency};
    return ax_noise_fractal3(n,q,octaves,2.03,0.5,0);
}
/** Snaps a unit value onto smoothed terraces, giving flat tops and steep risers. */
static double terrace(double value,double steps,double softness)
{
    double scaled=value*steps,base=floor(scaled);
    return (base+ramp(0.5-softness,0.5+softness,scaled-base))/steps;
}
/** Evaluates one landform family as a unit height roughly in [-0.4,0.9]; features are sized in meters. */
static double style_height(const AxTerrain *t,Style style,const double p[3])
{
    switch (style) {
    case STYLE_HILLS: return 0.28*fbm(&t->shape,p,1/190.0,4)+0.04*fbm(&t->detail,p,1/38.0,2);
    case STYLE_DUNES: {
        double warped[3];
        double q[3]={p[0]/160,p[1]/160,p[2]/160};
        ax_noise_warp3(&t->shape,q,0.9,warped);
        double wave=1-fabs(sin((warped[0]*0.8+warped[2]*0.6)*3.1)),ridge=wave*wave;
        return -0.1+0.22*ridge+0.12*fbm(&t->detail,p,1/260.0,2);
    }
    case STYLE_MESA: {
        double plateau=0.5+0.5*fbm(&t->shape,p,1/340.0,3);
        double canyon=1-ramp(0.0,0.08,fabs(fbm(&t->landforms,p,1/330.0,2)));
        return 0.85*terrace(plateau,5,0.16)-0.3-0.55*canyon;
    }
    case STYLE_SPIRES: {
        double q[3]={p[0]/95,p[1]/95,p[2]/95};
        double d=ax_noise_cellular3(&t->landforms,q);
        double broad=ramp(-0.15,0.35,fbm(&t->shape,p,1/260.0,2));
        double fall=1-ramp(0.07,0.44,d),dome=fall*fall*(3-2*fall);
        return -0.25+0.1*fbm(&t->detail,p,1/90.0,2)+1.0*dome*(0.4+0.6*broad)*(0.6+0.4*ramp(-0.2,0.4,fbm(&t->detail,p,1/130.0,1)));
    }
    case STYLE_PLAINS: return 0.1*fbm(&t->shape,p,1/320.0,3)+0.03*fbm(&t->detail,p,1/45.0,2);
    case STYLE_CRATERS: return 0.1*fbm(&t->shape,p,1/230.0,3)+0.55*ax_terrain_craters(t,p,1/170.0)+0.35*ax_terrain_craters(t,p,1/60.0);
    case STYLE_CONES: {
        double q[3]={p[0]/340,p[1]/340,p[2]/340};
        double d=ax_noise_cellular3(&t->landforms,q);
        double fall=1-ramp(0.0,0.5,d),cone=fall*fall*(3-2*fall),bowl=1-ramp(0.0,0.16,d);
        return -0.3+0.08*fbm(&t->detail,p,1/70.0,3)+1.1*cone-0.55*bowl*cone;
    }
    case STYLE_GLACIER: {
        double crack=1-ramp(0.0,0.05,fabs(fbm(&t->landforms,p,1/150.0,2)));
        return 0.08*fbm(&t->shape,p,1/310.0,3)-0.45*crack*ramp(-0.1,0.3,fbm(&t->shape,p,1/500.0,1));
    }
    case STYLE_MARIA: return 0.05*fbm(&t->shape,p,1/280.0,2)+0.3*ax_terrain_craters(t,p,1/210.0)*ramp(0.0,0.5,fbm(&t->landforms,p,1/400.0,1)+0.4)+0.12*ax_terrain_craters(t,p,1/38.0);
    case STYLE_HIGHLANDS: return 0.2*fbm(&t->shape,p,1/160.0,4)+0.4*ax_terrain_craters(t,p,1/120.0)+0.25*ax_terrain_craters(t,p,1/44.0)+0.1*ax_terrain_craters(t,p,1/18.0);
    case STYLE_CANYONS: {
        double rim=ramp(0.0,0.2,fabs(fbm(&t->landforms,p,1/260.0,3)));
        return 0.35*rim-0.3+0.1*fbm(&t->detail,p,1/80.0,3);
    }
    }
    return 0;
}
/** Splits a planet into three smoothly blended biome regions from one low-frequency field. */
static void biome_weights(const AxTerrain *t,const double p[3],double weights[AX_TERRAIN_BIOMES])
{
    double u=fbm(&t->broad,p,1.6/t->radius,3);
    double upper=ramp(0.12,0.3,u),lower=ramp(-0.3,-0.12,u);
    weights[0]=1-lower; weights[1]=lower*(1-upper); weights[2]=lower*upper;
}
/** Returns the generated kind's archetype row. */
static const Archetype *archetype(const AxTerrain *t)
{
    return &archetypes[t->kind-AX_TERRAIN_VERDANT];
}
/** Returns the planet's n-th chosen biome. */
static const Biome *biome(const AxTerrain *t,size_t n)
{
    return &archetype(t)->pool[t->biome_pick[n]];
}
void ax_archetype_init(AxTerrain *t,uint64_t seed)
{
    uint64_t h=ax_noise_hash64(seed^UINT64_C(0xc2b2ae3d27d4eb4f));
    uint8_t order[AX_TERRAIN_BIOME_POOL];
    for (uint8_t i=0;i<AX_TERRAIN_BIOME_POOL;++i) order[i]=i;
    for (size_t i=0;i<AX_TERRAIN_BIOMES;++i) {
        size_t j=i+(size_t)(h%(AX_TERRAIN_BIOME_POOL-i));
        uint8_t swap=order[i]; order[i]=order[j]; order[j]=swap;
        t->biome_pick[i]=order[i];
        h=ax_noise_hash64(h);
    }
    t->feature_scale=0.75+0.65*(double)(h>>11)*0x1p-53;
    for (size_t k=0;k<3;++k) { h=ax_noise_hash64(h); t->tint[k]=0.9+0.2*(double)(h>>11)*0x1p-53; }
}
double ax_archetype_height(const AxTerrain *t,const double position[3],AxTerrainClimate *climate)
{
    double weights[AX_TERRAIN_BIOMES],height=0,p[3]={position[0],position[1],position[2]};
    double r=hypot(hypot(p[0],p[1]),p[2]);
    if (r>0) for (size_t k=0;k<3;++k) p[k]*=t->radius/r;
    biome_weights(t,p,weights);
    double scaled[3]={p[0]/t->feature_scale,p[1]/t->feature_scale,p[2]/t->feature_scale};
    for (size_t i=0;i<AX_TERRAIN_BIOMES;++i) if (weights[i]>0)
        height+=weights[i]*fmax(-1,fmin(1,style_height(t,biome(t,i)->style,scaled)));
    height*=0.9*t->relief;
    if (climate) {
        *climate=(AxTerrainClimate){.elevation=height,.temperature=0.5,.moisture=0.5,.cover=0.5};
        for (size_t i=0;i<AX_TERRAIN_BIOMES;++i) climate->biome[i]=weights[i];
    }
    return height;
}
/** Carves air out of rock only inside a depth window; returns the field raised to the carved distance. */
static double carve(double field,double distance,double gate)
{
    return fmax(field,distance-(1-gate)*400);
}
double ax_archetype_density(const AxTerrain *t,const double p[3],bool caves,AxTerrainClimate *climate)
{
    double r=hypot(hypot(p[0],p[1]),p[2]);
    double height=ax_archetype_height(t,p,climate),field=r-t->radius-height;
    double surface=exp(-field*field/400);
    if (surface>0.002) field+=0.08*t->relief*surface*fbm(&t->detail,p,1/48.0,2);
    double depth=-field;
    if (!caves || t->cave_depth<=0 || depth<4 || depth>t->cave_depth) return field;
    double reach=t->cave_depth;
    double shallow=ramp(4,22,depth)*(1-ramp(80,110,depth));
    if (shallow>0) {
        double a=fbm(&t->landforms,p,1/90.0,2),b=fbm(&t->detail,p,1/90.0,2);
        field=carve(field,(0.07-hypot(a,b))*90,shallow);
    }
    double deep=ramp(70,120,depth)*(1-ramp(reach*0.9,reach,depth));
    if (deep>0) {
        double a=fbm(&t->landforms,p,1/230.0+0.0,2),b=fbm(&t->shape,p,1/230.0,2);
        field=carve(field,(0.075-hypot(a,b))*230,deep);
        double q[3]={p[0]/150,p[1]/150,p[2]/150};
        field=carve(field,(0.3-ax_noise_cellular3(&t->strata,q))*150,deep);
    }
    return field;
}
void ax_archetype_color(const AxTerrain *t,const AxTerrainClimate *climate,double radial,double slope,double rgb[3])
{
    const Archetype *a=archetype(t);
    double height=radial-t->radius-climate->elevation;
    double ground[3]={0},high[3]={0};
    double level=fmax(0,fmin(1,0.5+climate->elevation/(1.8*t->relief)));
    for (size_t i=0;i<AX_TERRAIN_BIOMES;++i) for (size_t k=0;k<3;++k) {
        ground[k]+=climate->biome[i]*biome(t,i)->palette.ground[k]*t->tint[k];
        high[k]+=climate->biome[i]*biome(t,i)->palette.high[k]*t->tint[k];
    }
    for (size_t k=0;k<3;++k) rgb[k]=fmin(255,ground[k]+(high[k]-ground[k])*ramp(0.45,0.8,level));
    double band=0.5+0.5*sin(radial*0.05+3*climate->biome[1]+7*climate->biome[2]);
    double cliff=ramp(0.78,0.5,slope);
    for (size_t k=0;k<3;++k) {
        double strata=0,second=0;
        for (size_t i=0;i<AX_TERRAIN_BIOMES;++i) { strata+=climate->biome[i]*biome(t,i)->palette.strata[0][k]*t->tint[k]; second+=climate->biome[i]*biome(t,i)->palette.strata[1][k]*t->tint[k]; }
        rgb[k]+=(strata+(second-strata)*ramp(0.35,0.65,band)-rgb[k])*cliff;
    }
    double underground=ramp(-0.15*t->relief-3,-0.15*t->relief-12,height);
    double depth_fraction=fmax(0,fmin(1,1-(radial-0)/t->radius));
    for (size_t k=0;k<3;++k) {
        double wall=a->deep[k]*(0.7+0.3*band)+(a->core[k]-a->deep[k])*ramp(0.55,0.95,depth_fraction);
        rgb[k]+=(wall-rgb[k])*underground;
    }
}
