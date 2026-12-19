/* bloom_up.frag -- Custom upsampling fragment shader used for bloom generation
 *
 * Original implementation by Jorge Jiménez, presented at SIGGRAPH 2014
 * (used in Call of Duty: Advanced Warfare)
 *
 * Copyright (c) 2014 Jorge Jiménez
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#version 330 core

#include <ubo/frame.glsl>

// ================================
// In - Varyings
// ================================

noperspective in vec2 vTexCoord;

// ================================
// Out - Fragments
// ================================

layout (location = 0) out vec4 FragColor;

// ================================
// Samplers & Uniforms
// ================================

uniform sampler2D uTexture;
uniform vec2 uTexelSize;    //< Reciprocal of the resolution of the source being sampled
uniform float uWeight;      //< Share of the source in the blend with the destination level

// ================================
// Main Function
// ================================

#define TAP(uv) texture(uTexture, F_ClampTexCoord(uTexture, (uv)))

void main()
{
    vec2 texCoord = F_TexCoord(uTexture, vTexCoord);

    float x = uTexelSize.x;
    float y = uTexelSize.y;

    // Take 9 samples around current texel:
    // a - b - c
    // d - e - f
    // g - h - i

    vec3 a = TAP(vec2(texCoord.x - x, texCoord.y + y)).rgb;
    vec3 b = TAP(vec2(texCoord.x,     texCoord.y + y)).rgb;
    vec3 c = TAP(vec2(texCoord.x + x, texCoord.y + y)).rgb;

    vec3 d = TAP(vec2(texCoord.x - x, texCoord.y)).rgb;
    vec3 e = TAP(vec2(texCoord.x,     texCoord.y)).rgb;
    vec3 f = TAP(vec2(texCoord.x + x, texCoord.y)).rgb;

    vec3 g = TAP(vec2(texCoord.x - x, texCoord.y - y)).rgb;
    vec3 h = TAP(vec2(texCoord.x,     texCoord.y - y)).rgb;
    vec3 i = TAP(vec2(texCoord.x + x, texCoord.y - y)).rgb;

    // Apply weighted distribution, by using a 3x3 tent filter:
    //  1   | 1 2 1 |
    // -- * | 2 4 2 |
    // 16   | 1 2 1 |

    vec3 color = e*4.0;
    color += (b+d+f+h)*2.0;
    color += (a+c+g+i);

    FragColor = vec4(color / 16.0, uWeight);
}
