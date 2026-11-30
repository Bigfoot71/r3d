/* denoiser_sparse.frag -- Sparse denoiser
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

#include <wrap/view.glsl>
#include <lib/math.glsl>

// ================================
// In - Varyings
// ================================

noperspective in vec2 vTexCoord;

// ================================
// Out - Fragments
// ================================

out vec4 FragColor;

// ================================
// Samplers & Uniforms
// ================================

uniform sampler2D uSourceTex;
uniform sampler2D uNormalTex;
uniform sampler2D uDepthTex;

uniform float uNormalSharpness;
uniform float uDepthSharpness;
uniform float uInvBlurRadius2;  // 1.0 / (uBlurRadius*uBlurRadius)
uniform float uBlurRadius;

// ================================
// Sampling Kernel
// ================================

const int KERNEL_SIZE = 8;

const vec2 DISK[8] = vec2[8](
    vec2( 0.8376,  0.1478),
    vec2( 0.3502,  0.2715),
    vec2(-0.1253,  0.8960),
    vec2(-0.3420,  0.2562),
    vec2(-0.8573, -0.1832),
    vec2(-0.3472, -0.3570),
    vec2( 0.1599, -0.9071),
    vec2( 0.3951, -0.2541)
);

// ================================
// Helper Macros
// ================================

#define OFFSCREEN(sc, res) (any(lessThan(sc, ivec2(0))) || any(greaterThanEqual(sc, res)))

// ================================
// Main Function
// ================================

void main()
{
    ivec2 resolution = ivec2(F_RegionSize(uSourceTex));
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);
    vec2 invTexSize = 1.0 / vec2(textureSize(uSourceTex, 0));

    vec3 cp = V_GetViewPosition(uDepthTex, pixCoord); 
    vec3 cn = V_GetViewNormal(uNormalTex, pixCoord);
    vec4 cc = texelFetch(uSourceTex, pixCoord, 0);

    vec4 result = cc;
    float weightSum = 1.0;

    for (int i = 0; i < KERNEL_SIZE; i++)
    {
        vec2 offset = DISK[i] * uBlurRadius;
        ivec2 iSampleCoord = ivec2(gl_FragCoord.xy + offset);

        if (OFFSCREEN(iSampleCoord, resolution)) continue;
        vec2 fSampleCoord = (gl_FragCoord.xy + offset) * invTexSize;

        vec3 sp = V_GetViewPosition(uDepthTex, iSampleCoord);
        vec3 sn = V_GetViewNormal(uNormalTex, iSampleCoord);
        vec4 sc = textureLod(uSourceTex, F_ClampTexCoord(uSourceTex, fSampleCoord), 0);

        float planeDist = dot(sp - cp, cn);
        float normalDiff = 1.0 - dot(cn, sn);

        float w = exp(
            -dot(offset, offset) * uInvBlurRadius2
            -planeDist * planeDist * uDepthSharpness
            -normalDiff * normalDiff * uNormalSharpness
        );

        result += sc * w;
        weightSum += w;
    }

    FragColor = result / weightSum;
}
