/* vfog_transmittance.frag -- Fragment shader of volumetric fog transmittance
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

#include <lib/math.glsl>
#include <ubo/view.glsl>
#include <ubo/env.glsl>

// ================================
// In - Varyings
// ================================

noperspective in vec2 vTexCoord;

// ================================
// Out - Fragments
// ================================

out vec4 FragColor; // rgb = emission, a = transmittance (composed via blend mode)

// ================================
// Samplers & Uniforms
// ================================

uniform sampler2D uDepthTex;

// ================================
// Main Function
// ================================

void main()
{
    float depth = texelFetch(uDepthTex, ivec2(gl_FragCoord.xy), 0).r;
    float rayDist = min(depth, uVFog.dist);

    // Analytic transmittance over the full ray distance
    float sigmaT = uVFog.scatteringDensity + uVFog.absorptionDensity;
    float transmittance = exp(-sigmaT * rayDist);

    // Emission fills the volume proportionally to extinction
    float extinction = 1.0 - transmittance;
    vec3 emission = uVFog.emissionColor.rgb * (uVFog.emissionEnergy * extinction);

    // Scale effect on sky pixels
    if (depth >= uView.far)
    {
        transmittance = mix(1.0, transmittance, uVFog.skyAffect);  // 0 = no effect, 1 = full effect
        emission *= uVFog.skyAffect;                               // mix(vec3(0), emission, t) == emission * t
    }

    FragColor = vec4(emission, transmittance);
}
