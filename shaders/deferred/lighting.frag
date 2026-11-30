/* lighting.frag -- Fragment shader accumulating direct lighting of all lights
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

#include <lib/math.glsl>
#include <lib/pbr.glsl>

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
// Uniforms
// ================================

uniform sampler2D uAlbedoTex;
uniform sampler2D uNormalTex;
uniform sampler2D uDepthTex;
uniform sampler2D uOrmTex;

uniform sampler2DArrayShadow uShadowDirTex;
uniform sampler2DArrayShadow uShadowSpotTex;
uniform samplerCubeArrayShadow uShadowOmniTex;

// ================================
// Helper Includes
// ================================

#include <wrap/light.glsl>
#include <wrap/view.glsl>

// ================================
// Main Function
// ================================

void main()
{
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);

    /* Reconstruct the surface */

    float depth = texelFetch(uDepthTex, pixCoord, 0).r;
    vec3 albedo = texelFetch(uAlbedoTex, pixCoord, 0).rgb;
    vec4 orm = texelFetch(uOrmTex, pixCoord, 0);

    LightSurface surface;
    surface.P = V_GetWorldPosition(vTexCoord, depth);
    surface.depth = depth;
    surface.N = V_GetWorldNormal(uNormalTex, pixCoord);
    surface.V = normalize(uView.position - surface.P);
    surface.NoV = max(dot(surface.N, surface.V), 1e-4);
    surface.F0 = PBR_F0(orm.b, orm.w, albedo);
    surface.roughness = orm.g;

    /* Accumulate all the lights */

    vec3 diff = vec3(0.0);
    vec3 spec = vec3(0.0);

    L_ComputeDirect(surface, vTexCoord, diff, spec);

    FragRadiance = vec4(diff * albedo * (1.0 - orm.b), 1.0);
    FragSpecular = vec4(spec, 1.0);
}
