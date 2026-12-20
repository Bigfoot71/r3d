/* vfog_radiance.frag -- Fragment shader of volumetric fog radiance
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#version 330 core

// ================================
// Extensions
// ================================

#extension GL_ARB_texture_cube_map_array : enable

// ================================
// Includes
// ================================

#include <lib/color.glsl>
#include <lib/math.glsl>
#include <ubo/env.glsl>

// ================================
// In - Varyings
// ================================

noperspective in vec2 vTexCoord;

// ================================
// Out - Fragments
// ================================

out vec3 FragRadiance;

// ================================
// Samplers & Uniforms
// ================================

uniform sampler2D uDepthTex;

uniform sampler2DArrayShadow uShadowDirTex;
uniform sampler2DArrayShadow uShadowSpotTex;
uniform samplerCubeArrayShadow uShadowOmniTex;

// ================================
// Helper Includes
// ================================

#include <wrap/light.glsl>
#include <wrap/view.glsl>

// ================================
// Helper Functions
// ================================

float PhaseFunction_Schlick(vec3 w0, vec3 w1)
{
    // Both vectors assumed normalized; skip length division
    float cosTheta = dot(w0, w1);
    float nom = 1.0 - uVFog.anisotropy * uVFog.anisotropy;
    float denom = 4.0 * M_PI * (1.0 + uVFog.anisotropy * cosTheta) * (1.0 + uVFog.anisotropy * cosTheta);
    return nom / denom;
}

// Unshadowed in-scattered light of one light at a march position, without the scattering terms
vec3 VFog_LightScattering(Light light, bool directional, vec3 P, vec3 toCamera)
{
    vec3 L = -light.direction;
    float atten = 1.0;

    if (!directional)
    {
        vec3 Ldelta = light.position - P;
        float Ldist = length(Ldelta);
        if (Ldist >= light.range) return vec3(0.0);

        L = Ldelta / max(Ldist, 1e-4);
        atten = L_Attenuation(light, L, Ldist);
    }

    return light.color * light.fogEnergy * atten * PhaseFunction_Schlick(L, toCamera);
}

// ================================
// Main Function
// ================================

void main()
{
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);

    float depth = texelFetch(uDepthTex, pixCoord, 0).r;
    vec3 P = V_GetWorldPosition(vTexCoord, depth);

    vec3 toFrag = P - uView.position;
    float fragDist = length(toFrag);
    vec3 rayDir = toFrag / max(fragDist, 1e-6);
    vec3 toCamera = -rayDir;

    float rayDist = min(fragDist, uVFog.dist);
    mat2 diskRot = L_ShadowDebandingMatrix(gl_FragCoord.xy);

    // Samples are at '(jitter + n) * stepSize' along the ray, jittered to break up banding
    float step = uVFog.stepSize;
    float jitter = M_HashIGN(gl_FragCoord.xy, uFrame.jitterIndex);

    // Homogeneous medium, the transmittance at a distance 't' is 'exp(-sigmaT * t)'
    float sigmaT = uVFog.scatteringDensity + uVFog.absorptionDensity;
    float transmittanceStep = exp(-sigmaT * step);

    vec3 radiance = vec3(0.0);

    /* --- Directional lights, along the whole ray --- */

    int dirEnd = uLightDir.x + uLightDir.y;

    for (int i = 0; i < dirEnd; i++)
    {
        Light light = L_GetLight(i);
        if (light.fogEnergy == 0.0) continue;

        bool shadowed = (i >= uLightDir.x);
        Shadow shadow;
        if (shadowed) shadow = L_GetShadow(light.shadow);

        float t = jitter * step;
        float transmittance = exp(-sigmaT * t);

        for (; t < rayDist; t += step)
        {
            vec3 marchPos = uView.position + rayDir * t;
            vec3 Ls = VFog_LightScattering(light, true, marchPos, toCamera);
            if (shadowed) Ls *= L_SampleShadowDir(shadow, light.range, marchPos, depth, 1.0, diskRot);
            radiance += Ls * transmittance;
            transmittance *= transmittanceStep;
        }
    }

    /* --- Local lights of the tile, over their chord --- */

    ivec3 local = L_GetColumnLights(vTexCoord);
    int localEnd = local.x + local.y;
    int shadowedEnd = localEnd + local.z;

    for (int i = local.x; i < shadowedEnd; i++)
    {
        Light light = L_GetLight(L_GetListLight(i));
        if (light.fogEnergy == 0.0) continue;

        // Chord of the light sphere along the ray
        vec3 toLight = light.position - uView.position;
        float tCenter = dot(toLight, rayDir);
        float halfChord2 = light.range * light.range - (dot(toLight, toLight) - tCenter * tCenter);
        if (halfChord2 <= 0.0) continue;

        float halfChord = sqrt(halfChord2);
        float tEnter = max(tCenter - halfChord, 0.0);
        float tExit = min(tCenter + halfChord, rayDist);

        // First sample of the jittered grid in the chord
        float t = (ceil(tEnter / step - jitter) + jitter) * step;
        float transmittance = exp(-sigmaT * t);
        bool shadowed = (i >= localEnd);

        for (; t < tExit; t += step)
        {
            vec3 marchPos = uView.position + rayDir * t;
            vec3 Ls = VFog_LightScattering(light, false, marchPos, toCamera);
            if (shadowed && Ls != vec3(0.0)) Ls *= L_SampleShadowLocal(light, marchPos, 1.0, diskRot);
            radiance += Ls * transmittance;
            transmittance *= transmittanceStep;
        }
    }

    radiance *= uVFog.scatteringDensity * uVFog.scatteringColor.rgb * step;

    // Attenuate contribution on sky pixels
    FragRadiance = (depth >= uView.far) ? radiance * uVFog.skyAffect : radiance;
    FragRadiance = C_Tonemap(FragRadiance);
}
