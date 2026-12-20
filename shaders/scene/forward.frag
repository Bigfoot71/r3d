/* forward.frag -- Fragment shader used for forward shading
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

#include <ubo/frame.glsl>
#include <ubo/view.glsl>
#include <lib/math.glsl>
#include <lib/pbr.glsl>

// ================================
// In - Varyings
// ================================

smooth in vec3 vPosition;
smooth in vec2 vTexCoord;
flat   in vec3 vEmission;
smooth in vec4 vColor;
smooth in mat3 vTBN;

smooth in float vLinearDepth;

// ================================
// Out - Fragments
// ================================

layout(location = 0) out vec4 FragColor;

// ================================
// Samplers & Uniforms
// ================================

uniform sampler2D uAlbedoMap;
uniform sampler2D uEmissionMap;
uniform sampler2D uNormalMap;
uniform sampler2D uOrmMap;

uniform sampler2DArrayShadow uShadowDirTex;
uniform sampler2DArrayShadow uShadowSpotTex;
uniform samplerCubeArrayShadow uShadowOmniTex;

uniform sampler2D uIrradianceTex;
uniform samplerCubeArray uPrefilterTex;
uniform sampler2D uBrdfLutTex;

uniform float uAlphaCutoff;
uniform float uCutoffSign;
uniform float uNormalScale;
uniform float uOcclusion;
uniform float uRoughness;
uniform float uMetalness;
uniform float uSpecular;

// ================================
// Herlper Includes
// ================================

#include <wrap/ambient.glsl>
#include <wrap/light.glsl>
#include <wrap/fog.glsl>

// ================================
// User Override
// ================================

#include <user/scene.frag>

// ================================
// Main Function
// ================================

void main()
{
    /* Sample material maps */

    SceneFragment(vTexCoord, vTBN, uAlphaCutoff, uCutoffSign);

    vec3 ORM = vec3(OCCLUSION, ROUGHNESS, METALNESS);
    mat3 TBN = mat3(TANGENT, BITANGENT, NORMAL);

    /* Compute F0 (reflectance at normal incidence) and diffuse coefficient */

    vec3 F0 = PBR_F0(METALNESS, SPECULAR, ALBEDO);
    vec3 kD = (1.0 - METALNESS) * ALBEDO;

    /* Sample normal map and compute final normal */

    vec3 N = normalize(TBN * M_NormalScale(texture(uNormalMap, vTexCoord).rgb * 2.0 - 1.0, uNormalScale));
    if (!gl_FrontFacing) N = -N; // Flip for back facing triangles with double sided meshes

    /* Compute view direction and the dot product of the normal and view direction */

    vec3 V = normalize(uView.position - vPosition);
    float NoV = max(dot(N, V), 1e-4);

    /* Accumulate the direct lighting of all lights */

    LightSurface surface;
    surface.P = vPosition;
    surface.depth = vLinearDepth;
    surface.N = N;
    surface.V = V;
    surface.NoV = NoV;
    surface.F0 = F0;
    surface.roughness = ORM.g;

    vec3 diff = vec3(0.0);
    vec3 spec = vec3(0.0);

    L_ComputeDirect(surface, gl_FragCoord.xy * uFrame.texelSize, diff, spec);
    diff *= kD;

    /* Compute ambient */

    ComputeAmbient(diff, spec, kD, ORM, F0, vPosition, N, V, NoV, gl_FragCoord.xy * uFrame.texelSize, vLinearDepth);

    /* Compute the final fragment color */

    FragColor = vec4(diff + spec + EMISSION, ALPHA);
    FragColor = FogColorMix(FragColor, vLinearDepth);
}
