/* light.glsl -- Light helpers wrapping UBO and LIB for direct use in shaders.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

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
    float r = M_TAU * M_HashIGN(fragCoord);
    float sr = sin(r), cr = cos(r);
    return mat2(vec2(cr, -sr), vec2(sr, cr));
}

vec4 L_ShadowProject(Shadow shadow, vec3 Pws)
{
    vec4 P = vec4(Pws, 1.0);
    return vec4(dot(shadow.viewProj[0], P), dot(shadow.viewProj[1], P), dot(shadow.viewProj[2], P), dot(shadow.viewProj[3], P));
}

float L_SampleShadowDir(Shadow shadow, float range, vec3 Pws, float Zvs, float NoL, mat2 diskRot)
{
    vec4 Pls = L_ShadowProject(shadow, Pws);
    vec3 projCoords = Pls.xyz / Pls.w * 0.5 + 0.5;
    float bias = shadow.depthBias + shadow.slopeBias * (1.0 - NoL);
    float compareDepth = projCoords.z - bias;

    float visibility = 0.0;
    for (int i = 0; i < SHADOW_SAMPLES; ++i)
    {
        vec2 offset = diskRot * VOGEL_DISK[i] * shadow.softness;
        visibility += texture(uShadowDirTex, vec4(projCoords.xy + offset, shadow.layer, compareDepth));
    }
    visibility /= float(SHADOW_SAMPLES);

    vec3 distToBorder = min(projCoords, 1.0 - projCoords);
    float edgeFade = smoothstep(0.0, 0.05, min(distToBorder.x, min(distToBorder.y, distToBorder.z)));
    float distFade = smoothstep(range, range * 0.75, Zvs);

    return mix(1.0, visibility, edgeFade * distFade * shadow.opacity);
}

float L_SampleShadowSpot(Shadow shadow, vec3 lightPos, vec3 Pws, float NoL, mat2 diskRot)
{
    float bias = shadow.depthBias + shadow.slopeBias * (1.0 - NoL);
    vec4 Pls = L_ShadowProject(shadow, Pws + normalize(lightPos - Pws) * bias);
    vec3 projCoords = Pls.xyz / Pls.w * 0.5 + 0.5;
    float compareDepth = projCoords.z;

    float visibility = 0.0;
    for (int i = 0; i < SHADOW_SAMPLES; ++i)
    {
        vec2 offset = diskRot * VOGEL_DISK[i] * shadow.softness;
        visibility += texture(uShadowSpotTex, vec4(projCoords.xy + offset, shadow.layer, compareDepth));
    }
    visibility /= float(SHADOW_SAMPLES);

    return mix(1.0, visibility, shadow.opacity);
}

float L_SampleShadowOmni(Shadow shadow, vec3 lightPos, vec3 Pws, float NoL, mat2 diskRot)
{
    vec3 lightToFrag = Pws - lightPos;
    float currentDepth = length(lightToFrag);

    float bias = shadow.depthBias + shadow.slopeBias * (1.0 - NoL);
    float compareDepth = (currentDepth - bias) / shadow.far;

    mat3 OBN = M_OrthonormalBasis(lightToFrag / currentDepth);

    float visibility = 0.0;
    for (int i = 0; i < SHADOW_SAMPLES; ++i)
    {
        vec2 diskOffset = diskRot * VOGEL_DISK[i] * shadow.softness;
        visibility += texture(uShadowOmniTex, vec4(OBN * vec3(diskOffset.xy, 1.0), shadow.layer), compareDepth);
    }
    visibility /= float(SHADOW_SAMPLES);

    return mix(1.0, visibility, shadow.opacity);
}

/* Shadow of a local light (spot/omni) */
float L_SampleShadowLocal(Light light, vec3 Pws, float NoL, mat2 diskRot)
{
    Shadow shadow = L_GetShadow(light.shadow);
    if (shadow.type == LIGHT_SPOT) return L_SampleShadowSpot(shadow, light.position, Pws, NoL, diskRot);
    return L_SampleShadowOmni(shadow, light.position, Pws, NoL, diskRot);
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

/* Unshadowed contribution of a light, returns false if it doesn't reach the surface */
bool L_Shade(Light light, bool directional, LightSurface s, out vec3 diff, out vec3 spec, out float NoL, out float atten)
{
    vec3 L = -light.direction;
    atten = 1.0;

    if (!directional)
    {
        vec3 Ldelta = light.position - s.P;
        float Ldist = length(Ldelta);
        if (Ldist >= light.range) return false;

        L = Ldelta / max(Ldist, 1e-4);
        atten = L_Attenuation(light, L, Ldist);
    }

    NoL = dot(s.N, L);
    if (NoL <= 0.0) return false;

    vec3 H = normalize(s.V + L);
    float LoH = max(dot(L, H), 0.0);
    float NoH = max(dot(s.N, H), 0.0);

    vec3 radiance = light.color * atten;
    diff = L_Diffuse(s.roughness, s.NoV, NoL, LoH) * radiance;
    spec = L_Specular(s.F0, s.roughness, s.NoV, NoL, NoH, LoH) * radiance * light.specular;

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
    float NoL, atten;

    int dirEnd = uLightDir.x + uLightDir.y;

    for (int i = 0; i < uLightDir.x; i++)
    {
        if (L_Shade(L_GetLight(i), true, s, d, sp, NoL, atten))
        {
            diff += d;
            spec += sp;
        }
    }

    for (int i = uLightDir.x; i < dirEnd; i++)
    {
        Light light = L_GetLight(i);
        if (L_Shade(light, true, s, d, sp, NoL, atten))
        {
            float shadow = L_SampleShadowDir(L_GetShadow(light.shadow), light.range, s.P, s.depth, NoL, diskRot);
            diff += d * shadow;
            spec += sp * shadow;
        }
    }

    ivec3 local = L_GetLocalLights(screenCoord, s.depth);
    int localEnd = local.x + local.y;
    int shadowedEnd = localEnd + local.z;

    for (int i = local.x; i < localEnd; i++)
    {
        if (L_Shade(L_GetLight(L_GetListLight(i)), false, s, d, sp, NoL, atten))
        {
            diff += d;
            spec += sp;
        }
    }

    for (int i = localEnd; i < shadowedEnd; i++)
    {
        Light light = L_GetLight(L_GetListLight(i));
        if (L_Shade(light, false, s, d, sp, NoL, atten))
        {
            float shadow = (atten > 1e-4) ? L_SampleShadowLocal(light, s.P, NoL, diskRot) : 1.0;
            diff += d * shadow;
            spec += sp * shadow;
        }
    }
}
