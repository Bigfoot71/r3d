/* blur_down.frag - Downsampling part of ARM dual filtering
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// Adapted from the ARM dual filtering method.
// See: https://community.arm.com/cfs-file/__key/communityserver-blogs-components-weblogfiles/00-00-00-20-66/siggraph2015_2D00_mmg_2D00_marius_2D00_notes.pdf

#version 330 core

#include <ubo/frame.glsl>

noperspective in vec2 vTexCoord;
uniform sampler2D uSourceTex;       //< Up level
out vec4 FragColor;

#define TAP(uv) texture(uSourceTex, F_ClampTexCoord(uSourceTex, (uv)))

void main()
{
    vec2 texCoord = F_TexCoord(uSourceTex, vTexCoord);

    vec2 halfPixel = 0.5 / vec2(textureSize(uSourceTex, 0));

    vec4 sum = TAP(texCoord) * 4.0;
    sum += TAP(texCoord - halfPixel.xy);
    sum += TAP(texCoord + halfPixel.xy);
    sum += TAP(texCoord + vec2(halfPixel.x, -halfPixel.y));
    sum += TAP(texCoord - vec2(halfPixel.x, -halfPixel.y));

    FragColor = sum / 8.0;
}
