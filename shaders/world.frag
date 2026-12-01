#version 450
#extension GL_GOOGLE_include_directive : require
#include "world_common.glsl"
#ifndef AX_WORLD_SHADOW
#define AX_WORLD_SHADOW 0
#endif
layout(location=0) in vec3 relative_position;
layout(location=1) in vec3 surface_normal;
layout(location=2) in vec3 albedo;
#if !AX_WORLD_SHADOW
#include "world_atlas.glsl"
layout(location=3) in vec3 planet_position;
layout(location=4) flat in float atlas_texel;
layout(location=5) flat in uint atlas_slot;
layout(set=0,binding=1) uniform sampler2DShadow shadow_map;
layout(location=0) out vec4 out_color;
/** Soft shadow from rotated Vogel-disk taps, so shadow-map texel stairs dither away instead of showing as hatching. */
float visibility(vec3 uv)
{
    if (any(lessThan(uv,vec3(0.001))) || any(greaterThan(uv,vec3(0.999)))) return 1.0;
    vec2 texel=1.0/vec2(textureSize(shadow_map,0));
    float receiver=uv.z-0.0003;
    float noise=fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(0.06711056,0.00583715))))*6.2831853;
    float lit=0.0;
    for (int i=0;i<12;++i) {
        float radius=sqrt((float(i)+0.5)/12.0)*2.2,angle=float(i)*2.3999632+noise;
        lit+=texture(shadow_map,vec3(uv.xy+vec2(cos(angle),sin(angle))*radius*texel,receiver));
    }
    vec2 edge=abs(uv.xy-0.5)*2.0;
    return mix(lit/12.0,1.0,smoothstep(0.8,1.0,max(edge.x,edge.y)));
}
#endif
void main()
{
#if !AX_WORLD_SHADOW
    vec2 plane=light_plane(relative_position);
    vec3 uv=vec3(plane.x*0.5+0.5,-plane.y*0.5+0.5,light_depth(relative_position));
    vec3 n=normalize(surface_normal);
    vec3 base=albedo;
    float footprint=length(fwidth(relative_position));
    float distance=length(relative_position);
    float far=atlas_slot!=0u && view.info.w>>1==0u ? atlas_weight(distance,atlas_texel) : 0.0;
    if (far>0.0) {
        vec3 coordinates=atlas_coordinates(planet_position,atlas_slot);
        float level=atlas_level(footprint,atlas_texel);
        base=mix(base,textureLod(atlas_color,coordinates,level).rgb,far);
        n=normalize(mix(n,normalize(textureLod(atlas_normal,coordinates,level).xyz*2.0-1.0),far));
    }
    uint mode=view.info.w>>1;
    if (mode!=0u) { out_color=vec4(mode==2u ? n*0.5+0.5 : vec3(0.8,0.9,1.0),1.0); return; }
    float diffuse=max(dot(n,view.sun.xyz),0.0);
    if (diffuse>0.0 && (view.info.w&1u)!=0u) diffuse*=visibility(uv);
    float elevation=dot(n,view.local_up.xyz)*0.5+0.5;
    vec3 ambient=mix(vec3(0.17,0.16,0.18),vec3(0.32,0.37,0.45),elevation);
    vec3 lit=pow(base,vec3(2.2))*(ambient+vec3(1.0,0.94,0.84)*diffuse*1.15);
    float density=view.sun.w>0.0 ? exp(-max(view.local_up.w,0.0)/view.sun.w)*0.00002 : 0.0;
    vec3 color=mix(lit,pow(haze_color(normalize(relative_position)),vec3(2.2)),min(0.6,1.0-exp(-distance*density)));
    out_color=vec4(pow(clamp(color,0.0,1.0),vec3(1.0/2.2)),1.0);
#endif
}
