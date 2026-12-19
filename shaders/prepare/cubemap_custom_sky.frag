/* cubemap_custom_sky.frag -- Base of custom custom skybox fragment shader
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

#include <ubo/frame.glsl>
#include <wrap/view.glsl>

// ================================
// In - Varyings
// ================================

in vec3 vPosition;
in vec2 vTexCoord;

// ================================
// Out - Fragments
// ================================

out vec4 FragColor;

// ================================
// Built-In: Input Variables
// ================================

vec3 POSITION = vec3(0.0);
vec2 TEXCOORD = vec2(0.0);
vec3 EYEDIR = vec3(0.0);
int FRAME_INDEX = 0;
float TIME = 0.0;

// ================================
// Built-In: Output Variables
// ================================

vec3 COLOR = vec3(0.0);

// ================================
// Helper Functions
// ================================

vec2 GetSphericalCoord(vec3 v)
{
    vec2 uv = vec2(atan(v.z, v.x), asin(v.y));
    uv *= vec2(0.1591, -0.3183); // negative Y, to flip axis
    uv += 0.5;
    return uv;
}

// ================================
// Main Function
// ================================

#define fragment()

void main()
{
    POSITION = vPosition;
    TEXCOORD = vTexCoord;
    EYEDIR = normalize(vPosition);
    FRAME_INDEX = uFrame.frameIndex;
    TIME = uFrame.time;

    fragment();

    FragColor = vec4(COLOR, 1.0);
}
