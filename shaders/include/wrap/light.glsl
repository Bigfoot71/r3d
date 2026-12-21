/* light.glsl -- Light helpers wrapping UBO and LIB for direct use in shaders.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "../ubo/frame.glsl"
#include "../ubo/light.glsl"
#include "../lib/pbr.glsl"

/* === Lighting === */

vec3 L_Diffuse(float roughness, float NoV, float NoL, float LoH)
{
    return vec3(PBR_Fd_Burley(roughness, NoV, NoL, LoH) * NoL);
}

vec3 L_Specular(vec3 F0, float roughness, float NoV, float NoL, float NoH, float LoH)
{
    roughness = max(roughness, 0.045);
    float alpha = roughness * roughness;

	float D = PBR_D_GGX(NoH, alpha);
	float V = PBR_V_SmithGGXCorrelated(NoV, NoL, alpha);
	vec3  F = PBR_F_Schlick(F0, LoH);

	return (D * V) * F * NoL;
}

/* === Shadows === */

#define SHADOW_SAMPLES 8

#define SHADOW_SPOT_RADIUS 0.25     //< Maximum filter radius, over the half size of the tile
#define SHADOW_OMNI_RADIUS 0.0625   //< Same, limited by the margin of the faces (OMNI_GUARD)

const vec2 VOGEL_DISK[8] = vec2[8](
    vec2(0.250000, 0.000000),
    vec2(-0.319290, 0.292496),
    vec2(0.048872, -0.556877),
    vec2(0.402444, 0.524918),
    vec2(-0.738535, -0.130636),
    vec2(0.699605, -0.445031),
    vec2(-0.234004, 0.870484),
    vec2(-0.446271, -0.859268)
);

mat2 L_ShadowDebandingMatrix(vec2 fragCoord)
{
    float r = M_TAU * M_HashIGN(fragCoord, uFrame.jitterIndex);
    float sr = sin(r), cr = cos(r);
    return mat2(vec2(cr, -sr), vec2(sr, cr));
}

vec4 L_ShadowProject(Shadow shadow, vec3 Pws)
{
    vec4 P = vec4(Pws, 1.0);
    return vec4(dot(shadow.viewProj[0], P), dot(shadow.viewProj[1], P), dot(shadow.viewProj[2], P), dot(shadow.viewProj[3], P));
}

/* Averages the visibility on a disk of the tile, 'p' is in [-1, 1] */
float L_FilterShadow(Shadow shadow, vec4 tile, vec2 p, float depth, float radius, mat2 diskRot)
{
    vec2 center = tile.xy + p * tile.z;
    vec2 lo = tile.xy - shadow.tileExtent;
    vec2 hi = tile.xy + shadow.tileExtent;

    float visibility = 0.0;
    for (int i = 0; i < SHADOW_SAMPLES; ++i)
    {
        vec2 uv = clamp(center + diskRot * VOGEL_DISK[i] * radius, lo, hi);
        visibility += texture(uShadowTex, vec4(uv, tile.w, depth));
    }
    return visibility / float(SHADOW_SAMPLES);
}

float L_SampleShadowDir(Shadow shadow, float range, vec3 Pws, float Zvs, float NoL, mat2 diskRot)
{
    vec3 p = L_ShadowProject(shadow, Pws).xyz;
    float bias = shadow.depthBias + shadow.slopeBias * (1.0 - NoL);
    float visibility = L_FilterShadow(shadow, L_GetShadowTile(shadow, 0), p.xy, p.z * 0.5 + 0.5 - bias, shadow.radius, diskRot);

    float edgeFade = smoothstep(1.0, 0.9, max(abs(p.x), abs(p.y)));
    float distFade = smoothstep(range, range * 0.75, Zvs);

    return mix(1.0, visibility, edgeFade * distFade * shadow.opacity);
}

float L_SampleShadowSpot(Shadow shadow, vec3 P, mat2 diskRot)
{
    vec4 p = L_ShadowProject(shadow, P);
    vec4 tile = L_GetShadowTile(shadow, 0);
    float radius = min(shadow.radius / p.w, SHADOW_SPOT_RADIUS * tile.z);
    return L_FilterShadow(shadow, tile, p.xy / p.w, p.z / p.w * 0.5 + 0.5, radius, diskRot);
}

float L_SampleShadowOmni(Shadow shadow, vec3 lightToP, mat2 diskRot)
{
    vec3 v = lightToP;
    vec3 a = abs(v);

    // Same faces as a cube map
    int face;
    vec3 p;
    if (a.x >= a.y && a.x >= a.z) face = (v.x > 0.0) ? 0 : 1, p = vec3((v.x > 0.0) ? -v.z : v.z, -v.y, a.x);
    else if (a.y >= a.z) face = (v.y > 0.0) ? 2 : 3, p = vec3(v.x, (v.y > 0.0) ? v.z : -v.z, a.y);
    else face = (v.z > 0.0) ? 4 : 5, p = vec3((v.z > 0.0) ? v.x : -v.x, -v.y, a.z);

    vec4 tile = L_GetShadowTile(shadow, face);
    float radius = min(shadow.radius / p.z, SHADOW_OMNI_RADIUS * tile.z);
    return L_FilterShadow(shadow, tile, p.xy / p.z, shadow.depthProj.x / p.z + shadow.depthProj.y, radius, diskRot);
}

/* Shadow of a local light (spot/omni) */
float L_SampleShadowLocal(int shadowTexel, vec3 lightPos, vec3 Pws, float NoL, mat2 diskRot)
{
    Shadow shadow = L_GetShadow(shadowTexel);

    float bias = shadow.depthBias + shadow.slopeBias * (1.0 - NoL);
    vec3 P = Pws + normalize(lightPos - Pws) * bias;

    float visibility = (shadow.type == LIGHT_SPOT)
        ? L_SampleShadowSpot(shadow, P, diskRot)
        : L_SampleShadowOmni(shadow, P - lightPos, diskRot);

    return mix(1.0, visibility, shadow.opacity);
}

float L_SampleShadowLocal(Light light, vec3 Pws, float NoL, mat2 diskRot)
{
    return L_SampleShadowLocal(light.shadow, light.position, Pws, NoL, diskRot);
}

/* === Attenuation === */

/* Distance and spot cone attenuation of a local light, 'L' and 'dist' from the point to the light */
float L_Attenuation(Light light, vec3 L, float dist)
{
    float atten = pow(1.0 - clamp(dist / light.range, 0.0, 1.0), light.falloff);
    float cone = clamp(dot(L, -light.direction) * light.coneScale + light.coneOffset, 0.0, 1.0);
    return atten * cone * cone * (3.0 - 2.0 * cone);
}

/* === Surface lighting === */

struct LightSurface {
    vec3 P;                 //< World position
    float depth;            //< Linear depth
    vec3 N;
    vec3 V;
    float NoV;
    vec3 F0;
    float roughness;
};

void L_Brdf(LightSurface s, vec3 L, float NoL, vec3 radiance, float specular, out vec3 diff, out vec3 spec)
{
    vec3 H = normalize(s.V + L);
    float LoH = max(dot(L, H), 0.0);
    float NoH = max(dot(s.N, H), 0.0);

    diff = L_Diffuse(s.roughness, s.NoV, NoL, LoH) * radiance;
    spec = L_Specular(s.F0, s.roughness, s.NoV, NoL, NoH, LoH) * radiance * specular;
}

/* Unshadowed contribution of a directional light, returns false if it doesn't reach the surface */
bool L_ShadeDir(int index, LightSurface s, out vec3 diff, out vec3 spec, out float NoL)
{
    vec3 L = -L_GetLightTexel(index, L_TEXEL_DIRECTION).xyz;

    NoL = dot(s.N, L);
    if (NoL <= 0.0) return false;

    vec4 color = L_GetLightTexel(index, L_TEXEL_COLOR);
    L_Brdf(s, L, NoL, color.rgb, color.w, diff, spec);

    return true;
}

/*
 * Accumulates the direct lighting of all the lights reaching the surface.
 * 'diff' is not multiplied by the diffuse color of the surface.
 */
void L_ComputeDirect(LightSurface s, vec2 screenCoord, inout vec3 diff, inout vec3 spec)
{
    mat2 diskRot = L_ShadowDebandingMatrix(gl_FragCoord.xy);
    vec3 d, sp;
    float NoL;

    int dirEnd = uLightDir.x + uLightDir.y;

    for (int i = 0; i < uLightDir.x; i++)
    {
        if (L_ShadeDir(i, s, d, sp, NoL))
        {
            diff += d;
            spec += sp;
        }
    }

    for (int i = uLightDir.x; i < dirEnd; i++)
    {
        if (L_ShadeDir(i, s, d, sp, NoL))
        {
            float range = L_GetLightTexel(i, L_TEXEL_POSITION).w;
            int shadowTexel = int(L_GetLightTexel(i, L_TEXEL_CONE).w);
            float shadow = L_SampleShadowDir(L_GetShadow(shadowTexel), range, s.P, s.depth, NoL, diskRot);
            diff += d * shadow;
            spec += sp * shadow;
        }
    }

    // Texels are fetched only as needed to reject a light,
    // each exit of the loop has a cost so tests are grouped

    ivec3 local = L_GetLocalLights(screenCoord, s.depth);
    int shadowedBegin = local.x + local.y;
    int localEnd = shadowedBegin + local.z;

    for (int i = local.x; i < localEnd; i++)
    {
        int index = C_GetIndex(i);
        vec4 position = L_GetLightTexel(index, L_TEXEL_POSITION);

        vec3 Ldelta = position.xyz - s.P;
        float Ldist = length(Ldelta);
        if (Ldist >= position.w) continue;

        vec3 L = Ldelta / max(Ldist, 1e-4);
        NoL = dot(s.N, L);

        vec4 direction = L_GetLightTexel(index, L_TEXEL_DIRECTION);
        vec4 cone = L_GetLightTexel(index, L_TEXEL_CONE);

        float c = clamp(dot(L, -direction.xyz) * cone.x + cone.y, 0.0, 1.0);
        if (NoL <= 0.0 || c <= 0.0) continue;

        float atten = pow(1.0 - clamp(Ldist / position.w, 0.0, 1.0), direction.w) * c * c * (3.0 - 2.0 * c);

        vec4 color = L_GetLightTexel(index, L_TEXEL_COLOR);
        L_Brdf(s, L, NoL, color.rgb * atten, color.w, d, sp);

        if (i >= shadowedBegin && atten > 1e-4)
        {
            float shadow = L_SampleShadowLocal(int(cone.w), position.xyz, s.P, NoL, diskRot);
            d *= shadow;
            sp *= shadow;
        }

        diff += d;
        spec += sp;
    }
}
