/* ambient.frag -- Fragment shader for applying ambient lighting for deferred shading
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

#include <lib/sampling.glsl>
#include <lib/color.glsl>
#include <lib/math.glsl>
#include <lib/pbr.glsl>
#include <ubo/env.glsl>

// ================================
// In - Varyings
// ================================

noperspective in vec2 vTexCoord;

// ================================
// Out - Fragments
// ================================

layout(location = 0) out vec4 FragRadiance;
layout(location = 1) out vec4 FragSpecular;

// ================================
// Samplers & Uniforms
// ================================

uniform sampler2D uAlbedoTex;
uniform sampler2D uNormalTex;
uniform sampler2D uGeomNormalTex;
uniform sampler2D uDepthTex;
uniform sampler2D uDepthHalfTex;
uniform sampler2D uNormalHalfTex;
uniform sampler2D uSsaoTex;
uniform sampler2D uSsgiTex;
uniform sampler2D uOrmTex;

uniform sampler2D uIrradianceTex;
uniform samplerCubeArray uPrefilterTex;
uniform sampler2D uBrdfLutTex;

// ================================
// Helper Includes
// ================================

#include <wrap/view.glsl>
#include <wrap/ambient.glsl>

// ================================
// Helper Functions
// ================================

// Multi-bounce fit from Jimenez et al. "Practical Real-Time Strategies for Accurate Indirect Occlusion"
// Modified: scalar, on the average albedo
float GTAO_MultiBounce(float visibility, vec3 albedo)
{
    float a = dot(albedo, vec3(1.0 / 3.0));
    float x = visibility;
    float b0 =  2.0404 * a - 0.3324;
    float b1 = -4.7951 * a + 0.6417;
    float b2 =  2.7552 * a + 0.6903;
    return max(x, ((x * b0 + b1) * x + b2) * x);
}

// ================================
// Main Function
// ================================

void main()
{
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);

    vec3 albedo = texelFetch(uAlbedoTex, pixCoord, 0).rgb;
    float depth = texelFetch(uDepthTex, pixCoord, 0).r;
    vec4 orm = texelFetch(uOrmTex, pixCoord, 0);

    vec3 P = V_GetWorldPosition(vTexCoord, depth);
    vec3 N = V_GetWorldNormal(uNormalTex, pixCoord);
    vec3 V = normalize(uView.position - P);
    float NoV = max(dot(N, V), 0.0);

    vec3 F0 = PBR_F0(orm.z, orm.w, albedo);
    vec3 kD = albedo * (1.0 - orm.z);

    vec3 indirect = vec3(0.0);

    if (uSsao.enabled || uSsgi.enabled)
    {
        vec3 geomN = V_GetViewNormal(uGeomNormalTex, pixCoord);
        vec2 depthGradient = V_GetDepthGradient(vTexCoord, depth, geomN);
        S_UpsampleWeights uw = S_ComputeUpsampleWeights(uDepthHalfTex, uNormalHalfTex, vTexCoord, depth, N, depthGradient, 0.01);

        float visibility = 1.0;

        if (uSsgi.enabled)
        {
            vec4 gi = S_Upsample(uSsgiTex, uw);
            visibility = pow(clamp(1.0 - (1.0 - gi.a) * uSsgi.aoIntensity, 0.0, 1.0), uSsgi.aoPower);
            indirect = C_UnTonemap(gi.rgb) * uSsgi.intensity * kD;
        }

        if (uSsao.enabled)
        {
            float ao = S_Upsample(uSsaoTex, uw).r;
            ao = clamp(1.0 - (1.0 - ao) * uSsao.intensity, 0.0, 1.0);
            visibility = min(visibility, ao);
        }

        orm.x *= GTAO_MultiBounce(visibility, albedo);
    }

    vec3 diff = vec3(0.0);
    vec3 spec = vec3(0.0);
    ComputeAmbient(diff, spec, kD, orm.rgb, F0, P, N, V, NoV, vTexCoord, depth);

    FragRadiance = vec4(diff + indirect, 1.0);
    FragSpecular = vec4(spec, 1.0);
}
