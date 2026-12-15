/* fxaa.frag -- Fragment shader for applying FXAA to the scene
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#version 330 core

// ================================
// FXAA Setup
// ================================

#define FXAA_PC 1
#define FXAA_GLSL_130 1

#define FXAA_GREEN_AS_LUMA 1

#ifndef FXAA_FAST_PIXEL_OFFSET
#   define FXAA_FAST_PIXEL_OFFSET 0
#endif

#ifndef FXAA_GATHER4_ALPHA
#   define FXAA_GATHER4_ALPHA 0
#endif

#if QUALITY_PRESET == 0
#   define FXAA_QUALITY__PRESET      12
#   define FXAA_EDGE_THRESHOLD       (1.0/4.0)
#   define FXAA_EDGE_THRESHOLD_MIN   (1.0/12.0)
#   define FXAA_SUBPIX               0.50
#elif QUALITY_PRESET == 1
#   define FXAA_QUALITY__PRESET      15
#   define FXAA_EDGE_THRESHOLD       (1.0/8.0)
#   define FXAA_EDGE_THRESHOLD_MIN   (1.0/16.0)
#   define FXAA_SUBPIX               0.75
#elif QUALITY_PRESET == 2
#   define FXAA_QUALITY__PRESET      23
#   define FXAA_EDGE_THRESHOLD       (1.0/8.0)
#   define FXAA_EDGE_THRESHOLD_MIN   (1.0/24.0)
#   define FXAA_SUBPIX               0.90
#elif QUALITY_PRESET == 3
#   define FXAA_QUALITY__PRESET      29
#   define FXAA_EDGE_THRESHOLD       (1.0/12.0)
#   define FXAA_EDGE_THRESHOLD_MIN   (1.0/24.0)
#   define FXAA_SUBPIX               1.00
#endif

// ================================
// Includes
// ================================

#include <ubo/frame.glsl>

// FXAA samples through textureLod/textureLodOffset, they are redirected to
// clamped versions so that its edge searches stay inside the rendered region

vec4 FxaaClampedLod(sampler2D tex, vec2 p, float lod)
{
    return textureLod(tex, F_ClampTexCoord(tex, p), lod);
}

vec4 FxaaClampedLodOffset(sampler2D tex, vec2 p, float lod, ivec2 offset)
{
    return textureLod(tex, F_ClampTexCoord(tex, p + vec2(offset) / vec2(textureSize(tex, 0))), lod);
}

#define textureLod FxaaClampedLod
#define textureLodOffset FxaaClampedLodOffset
#include "../external/Fxaa3_11.h"
#undef textureLod
#undef textureLodOffset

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

uniform sampler2D uSceneTex;
uniform sampler2D uDepthTex;    //< Hardware depth, written when this pass presents into the final target

// ================================
// Main Function
// ================================

void main()
{
    // FXAA works in texture space
    vec2 texCoord = F_TexCoord(uSceneTex, vTexCoord);
    vec2 texelSize = 1.0 / uFrame.targetSize;

    vec4 fxaaConsolePosPos = FxaaFloat4(
        texCoord - (0.5 * texelSize),
        texCoord + (0.5 * texelSize)
    );

    vec4 dummy = vec4(0.0);

    vec4 aa = FxaaPixelShader(
        texCoord,                   // pos
        fxaaConsolePosPos,          // fxaaConsolePosPos
        uSceneTex,                  // tex
        uSceneTex,                  // fxaaConsole360TexExpBiasNegOne
        uSceneTex,                  // fxaaConsole360TexExpBiasNegTwo
        texelSize,                  // fxaaQualityRcpFrame
        vec4(0.0),                  // fxaaConsoleRcpFrameOpt
        vec4(0.0),                  // fxaaConsoleRcpFrameOpt2
        vec4(0.0),                  // fxaaConsole360RcpFrameOpt2
        FXAA_SUBPIX,                // fxaaQualitySubpix
        FXAA_EDGE_THRESHOLD,        // fxaaQualityEdgeThreshold
        FXAA_EDGE_THRESHOLD_MIN,    // fxaaQualityEdgeThresholdMin
        0.0,                        // fxaaConsoleEdgeSharpness
        0.0,                        // fxaaConsoleEdgeThreshold
        0.0,                        // fxaaConsoleEdgeThresholdMin
        vec4(0.0)                   // fxaaConsole360ConstDir
    );

    // Not a fan of this, but we have to deal with transparent background...
    // Pixel coordinates from the texcoord, the pass can be offset in the final target
    ivec2 pixCoord = clamp(ivec2(vTexCoord * uFrame.screenSize), ivec2(0), ivec2(uFrame.screenSize) - 1);
    float alpha = texelFetch(uSceneTex, pixCoord, 0).a;

    FragColor = vec4(aa.rgb, alpha);
    gl_FragDepth = texelFetch(uDepthTex, pixCoord, 0).r;
}
