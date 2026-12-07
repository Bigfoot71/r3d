/* up_fsr_rcas.frag -- AMD FidelityFX FSR 1 sharpening pass (RCAS)
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// Sharpens the EASU output and writes it to the screen.

#version 330 core

#include <ubo/frame.glsl>

#define SHARPNESS 0.2   //< In stops, 0.0 is the sharpest

noperspective in vec2 vTexCoord;

uniform sampler2D uSourceTex;
uniform sampler2D uDepthTex;
uniform vec2 uOutputSize;

out vec4 FragColor;

ivec2 gOutputMax;

#define FSR_RCAS_F 1
vec4 FsrRcasLoadF(ivec2 p) { return texelFetch(uSourceTex, clamp(p, ivec2(0), gOutputMax), 0); }
void FsrRcasInputF(inout float r, inout float g, inout float b) { }

#include <wrap/fsr.glsl>

void main()
{
    gOutputMax = ivec2(uOutputSize) - 1;
    ivec2 pixel = clamp(ivec2(vTexCoord * uOutputSize), ivec2(0), gOutputMax);

    uvec4 con;
    FsrRcasCon(con, SHARPNESS);

    vec3 color;
    FsrRcasF(color.r, color.g, color.b, uvec2(pixel), con);
    FragColor = vec4(color, 1.0);

    ivec2 pixCoord = clamp(ivec2(vTexCoord * uFrame.screenSize), ivec2(0), ivec2(uFrame.screenSize) - 1);
    gl_FragDepth = texelFetch(uDepthTex, pixCoord, 0).r;
}
