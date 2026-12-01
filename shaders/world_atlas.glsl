layout(set=0,binding=7) uniform sampler2DArray atlas_color;
layout(set=0,binding=8) uniform sampler2DArray atlas_normal;

const float ATLAS_MARGIN=8.0;
const float ATLAS_MAX_LEVEL=3.0;

/** Maps a planet-space direction to atlas coordinates for the one-based body slot. */
vec3 atlas_coordinates(vec3 direction,uint slot)
{
    vec3 magnitude=abs(direction);
    int axis=magnitude.x>=magnitude.y && magnitude.x>=magnitude.z ? 0 : magnitude.y>=magnitude.z ? 1 : 2;
    vec2 face=vec2(direction[(axis+1)%3],direction[(axis+2)%3])/magnitude[axis];
    float size=float(textureSize(atlas_color,0).x);
    vec2 uv=(ATLAS_MARGIN+(face*0.5+0.5)*(size-2.0*ATLAS_MARGIN))/size;
    return vec3(uv,float((slot-1u)*6u+uint(axis*2+(direction[axis]>0.0 ? 1 : 0))));
}

/** Selects the mip level matching a pixel footprint, both in meters. */
float atlas_level(float footprint,float texel)
{
    return clamp(log2(max(footprint/texel,1.0)),0.0,ATLAS_MAX_LEVEL);
}

/** Weights the atlas over per-vertex appearance once vertex spacing at this distance exceeds the texel size. */
float atlas_weight(float distance,float texel)
{
    return smoothstep(25.0*texel,60.0*texel,distance);
}
