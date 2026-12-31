/* depth.frag -- Fragment shader used for shadow mapping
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

// ================================
// In - Varyings
// ================================

smooth in vec3 vPosition;       //< For custom shaders
smooth in vec2 vTexCoord;
smooth in vec2 vTexCoord2;      //< For custom shaders
smooth in vec4 vColor;

// ================================
// Samplers & Uniforms
// ================================

uniform sampler2D uAlbedoMap;
uniform float uAlphaCutoff;

// ================================
// User Override
// ================================

#include <user/scene.frag>

// ================================
// Main Function
// ================================

void main()
{
    // NOTE: The depth is automatically written
    SceneFragment(vTexCoord, vTexCoord2, mat3(1.0), uAlphaCutoff, 1.0);
}
