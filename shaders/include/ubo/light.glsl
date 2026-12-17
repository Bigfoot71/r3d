/* light.glsl -- Light uniform block and light buffers access.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// Lights are stored in GPU order: directional lights first, then local lights (spot/omni).
// Each group stores the lights without shadow first. Local lights are read through lists,
// from the cluster grid of the view or from a flat list when there is no grid (probe capture).

#define LIGHT_DIR   0
#define LIGHT_SPOT  1
#define LIGHT_OMNI  2

// Texels of a light
#define L_TEXEL_POSITION    0       //< position.xyz, range
#define L_TEXEL_DIRECTION   1       //< direction.xyz, falloff
#define L_TEXEL_COLOR       2       //< color * energy, specular
#define L_TEXEL_CONE        3       //< cone scale, cone offset, fog energy, shadow texel (-1 if none)

layout(std140) uniform LightBlock {
    ivec4 uLightGrid;               //< xyz: cluster grid size (x = 0 means flat list), w: logarithmic slices
    ivec4 uLightList;               //< Flat list: offset, count without shadow, count with shadow
    ivec2 uLightDir;                //< Directional lights: count without shadow, count with shadow
    vec2 uLightSlice;               //< Depth slice: (log(depth) or depth) * x + y
};

uniform samplerBuffer uLightDataTex;        //< 4 texels per light, then shadow parameters
uniform usamplerBuffer uLightClusterTex;    //< Per cluster: list offset, counts
uniform usamplerBuffer uLightIndexTex;      //< Light indices of all the lists

struct Light {
    vec3 position;
    float range;
    vec3 direction;
    float falloff;
    vec3 color;                     //< Premultiplied by the energy
    float specular;
    float coneScale;                //< Spot cone factor is 'theta * coneScale + coneOffset'
    float coneOffset;
    float fogEnergy;
    int shadow;                     //< Texel of the shadow parameters, -1 if none
};

struct Shadow {
    float softness;
    float opacity;
    float depthBias;
    float slopeBias;
    float far;
    float layer;
    int type;
    vec4 viewProj[4];               //< Rows of the view projection (dir/spot)
};

vec4 L_GetLightTexel(int index, int texel)
{
    return texelFetch(uLightDataTex, index * 4 + texel);
}

Light L_GetLight(int index)
{
    vec4 position = L_GetLightTexel(index, L_TEXEL_POSITION);
    vec4 direction = L_GetLightTexel(index, L_TEXEL_DIRECTION);
    vec4 color = L_GetLightTexel(index, L_TEXEL_COLOR);
    vec4 cone = L_GetLightTexel(index, L_TEXEL_CONE);

    Light light;
    light.position = position.xyz;
    light.range = position.w;
    light.direction = direction.xyz;
    light.falloff = direction.w;
    light.color = color.rgb;
    light.specular = color.w;
    light.coneScale = cone.x;
    light.coneOffset = cone.y;
    light.fogEnergy = cone.z;
    light.shadow = int(cone.w);

    return light;
}

Shadow L_GetShadow(int texel)
{
    vec4 t0 = texelFetch(uLightDataTex, texel + 0);
    vec4 t1 = texelFetch(uLightDataTex, texel + 1);

    Shadow shadow;
    shadow.softness = t0.x;
    shadow.opacity = t0.y;
    shadow.depthBias = t0.z;
    shadow.slopeBias = t0.w;
    shadow.far = t1.x;
    shadow.layer = t1.y;
    shadow.type = int(t1.z);

    if (shadow.type != LIGHT_OMNI)
    {
        for (int i = 0; i < 4; i++) shadow.viewProj[i] = texelFetch(uLightDataTex, texel + 2 + i);
    }

    return shadow;
}

/* Light index of an entry of the index list */
int L_GetListLight(int entry)
{
    return int(texelFetch(uLightIndexTex, entry).r);
}

/* Depth slice of a linear depth, may be outside [0, slice count) */
int L_GetSlice(float linearDepth)
{
    float d = (uLightGrid.w != 0) ? log(max(linearDepth, 1e-6)) : linearDepth;
    return int(floor(d * uLightSlice.x + uLightSlice.y));
}

/* List of a cluster: offset, count without shadow, count with shadow */
ivec3 L_GetClusterLights(vec2 screenCoord, int slice)
{
    ivec2 xy = clamp(ivec2(screenCoord * vec2(uLightGrid.xy)), ivec2(0), uLightGrid.xy - 1);
    uvec2 cluster = texelFetch(uLightClusterTex, xy.x + uLightGrid.x * (xy.y + uLightGrid.y * slice)).rg;
    return ivec3(cluster.x, cluster.y & 0xFFFFu, cluster.y >> 16u);
}

/* List of the local lights in all the slices of a screen position, for ray marching */
ivec3 L_GetColumnLights(vec2 screenCoord)
{
    ivec2 xy = clamp(ivec2(screenCoord * vec2(uLightGrid.xy)), ivec2(0), uLightGrid.xy - 1);
    uvec2 column = texelFetch(uLightClusterTex, uLightGrid.x * uLightGrid.y * uLightGrid.z + xy.x + uLightGrid.x * xy.y).rg;
    return ivec3(column.x, column.y & 0xFFFFu, column.y >> 16u);
}

/* List of the local lights at a screen position: offset, count without shadow, count with shadow */
ivec3 L_GetLocalLights(vec2 screenCoord, float linearDepth)
{
    if (uLightGrid.x == 0) return uLightList.xyz;

    int slice = L_GetSlice(linearDepth);
    if (slice < 0 || slice >= uLightGrid.z) return ivec3(0);

    return L_GetClusterLights(screenCoord, slice);
}
