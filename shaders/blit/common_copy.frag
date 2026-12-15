/* common_copy.frag -- Fast blit copy
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// NOTE: Must only be used between two regions of the same dimensions

#version 330 core

#include <ubo/frame.glsl>

noperspective in vec2 vTexCoord;

uniform sampler2D uSourceTex;
uniform sampler2D uDepthTex;
uniform vec2 uSourceSize;   //< Size of the copied region of the source

out vec4 FragColor;

void main()
{
    ivec2 srcCoord = clamp(ivec2(vTexCoord * uSourceSize), ivec2(0), ivec2(uSourceSize) - 1);
    ivec2 depthCoord = clamp(ivec2(vTexCoord * uFrame.screenSize), ivec2(0), ivec2(uFrame.screenSize) - 1);
    FragColor = texelFetch(uSourceTex, srcCoord, 0);
    gl_FragDepth = texelFetch(uDepthTex, depthCoord, 0).r;
}
