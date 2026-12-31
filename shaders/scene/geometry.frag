/* geometry.frag -- Fragment shader used for rendering in G-buffers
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
#include <lib/math.glsl>

#if defined(MOTION)
#include <ubo/temporal.glsl>
#endif // MOTION

// ================================
// In - Varyings
// ================================

smooth in vec3 vPosition;       //< For custom shaders
smooth in vec2 vTexCoord;
smooth in vec2 vTexCoord2;      //< For custom shaders
flat   in vec3 vEmission;
smooth in vec4 vColor;
smooth in mat3 vTBN;

smooth in float vLinearDepth;

#if defined(MOTION)
smooth in vec4 vClipPosition;
smooth in vec4 vPrevClipPosition;
#endif // MOTION

// ================================
// Out - Fragments
// ================================

layout(location = 0) out vec3  FragAlbedo;
layout(location = 1) out vec2  FragNormal;
layout(location = 2) out vec2  FragGeomNormal;
layout(location = 3) out vec4  FragORM;
layout(location = 4) out float FragDepth;
layout(location = 5) out vec3  FragRadiance;

#if defined(MOTION)
layout(location = 6) out vec2  FragVelocity;
#endif // MOTION

// ================================
// Samplers & Uniforms
// ================================

uniform sampler2D uAlbedoMap;
uniform sampler2D uNormalMap;
uniform sampler2D uEmissionMap;
uniform sampler2D uOrmMap;

uniform float uAlphaCutoff;
uniform float uNormalScale;
uniform float uOcclusion;
uniform float uRoughness;
uniform float uMetalness;
uniform float uSpecular;

// ================================
// User Override
// ================================

#include <user/scene.frag>

// ================================
// Main Function
// ================================

void main()
{
    SceneFragment(vTexCoord, vTexCoord2, vTBN, uAlphaCutoff, 1.0);

    mat3 TBN = mat3(TANGENT, BITANGENT, NORMAL);
    vec3 N = normalize(TBN * M_NormalScale(NORMAL_MAP * 2.0 - 1.0, uNormalScale));
    vec3 gN = NORMAL;

    // Flip for back facing triangles with double sided meshes
    if (!gl_FrontFacing) N = -N, gN = -gN;

    FragAlbedo     = ALBEDO;
    FragNormal     = M_EncodeOctahedral(N);
    FragGeomNormal = M_EncodeOctahedral(gN);
    FragORM        = vec4(OCCLUSION, ROUGHNESS, METALNESS, SPECULAR);
    FragDepth      = vLinearDepth;
    FragRadiance   = EMISSION;

#if defined(MOTION)
    FragVelocity   = T_Velocity(vClipPosition, vPrevClipPosition);
#endif // MOTION
}
