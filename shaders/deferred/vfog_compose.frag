/* vfog_compose.frag -- Fragment shader for volumetric fog radiance composition
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#version 330 core

// ================================
// Includes
// ================================

#include <lib/sampling.glsl>
#include <lib/color.glsl>

// ================================
// In - Varyings
// ================================

noperspective in vec2 vTexCoord;

// ================================
// Out - Fragments
// ================================

out vec4 FragRadiance;

// ================================
// Samplers & Uniforms
// ================================

uniform sampler2D uRadianceTex;
uniform sampler2D uDepthTex;
uniform sampler2D uDepthHalfTex;

// ================================
// Main Function
// ================================

void main()
{
    float refDepth = texelFetch(uDepthTex, ivec2(gl_FragCoord.xy), 0).r;
    FragRadiance = S_Upsample(uRadianceTex, uDepthHalfTex, vTexCoord, refDepth, vec2(0.0), 0.1);
    FragRadiance = C_UnTonemap(FragRadiance);
}
