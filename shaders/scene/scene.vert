/* scene.vert -- Common vertex shader for all scene render paths.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#version 330 core

// ================================
// Constants
// ================================

#define BILLBOARD_NONE   0
#define BILLBOARD_FRONT  1
#define BILLBOARD_Y_AXIS 2

// ================================
// Includes
// ================================

#include <ubo/frame.glsl>
#include <ubo/view.glsl>
#include <lib/math.glsl>

#if defined(MOTION)
#include <ubo/temporal.glsl>
#endif // MOTION

// ================================
// In - Attributes
// ================================

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec4 aTexCoord;     //< Second texture coordinates in ZW
layout(location = 2) in vec3 aNormal;
layout(location = 3) in vec4 aTangent;
layout(location = 4) in vec4 aColor;
layout(location = 5) in ivec4 aBoneIndices;
layout(location = 6) in vec4 aBoneWeights;

#if defined(MOTION)
layout(location = 7) in vec3 iPrevPosition;
layout(location = 8) in vec4 iPrevRotation;
layout(location = 9) in vec3 iPrevScale;
#endif // MOTION

layout(location = 10) in vec3 iPosition;
layout(location = 11) in vec4 iRotation;
layout(location = 12) in vec3 iScale;
layout(location = 13) in vec4 iColor;
layout(location = 14) in vec4 iCustom;

// ================================
// Out - Varyings
// ================================

smooth out vec3 vPosition;
smooth out vec2 vTexCoord;
smooth out vec2 vTexCoord2;
flat   out vec3 vEmission;
smooth out vec4 vColor;
smooth out mat3 vTBN;

#if defined(GEOMETRY) || defined(FORWARD) || defined(UNLIT)
smooth out float vLinearDepth;
#endif // GEOMETRY || FORWARD || UNLIT

#if defined(MOTION)
smooth out vec4 vClipPosition;
smooth out vec4 vPrevClipPosition;
#endif // MOTION

#if defined(DECAL)
smooth out mat4 vDecalProjection;
smooth out mat3 vDecalAxes;
#endif // DECAL

// ================================
// Samplers & Uniforms
// ================================

uniform sampler1D uBoneMatricesTex;

#if defined(MOTION)
uniform sampler1D uPrevBoneMatricesTex;
uniform mat4 uMatPrevModel;
#endif // MOTION

uniform mat4 uMatModel;
uniform mat4 uMatNormal;

uniform vec4 uAlbedoColor;
uniform vec3 uEmissionColor;
uniform float uEmissionEnergy;

uniform vec2 uTexCoordOffset;
uniform vec2 uTexCoordScale;
uniform bool uInstancing;

#if !defined(DECAL)
uniform bool uSkinning;
uniform int uBillboard;
#endif // !DECAL

#if defined(DEPTH)
uniform mat4 uMatInvView;   // inv view only for billboard modes
uniform mat4 uMatViewProj;
#endif // DEPTH

// ================================
// Helper Functions
// ================================

mat4 BoneMatrix(sampler1D bones, int boneID)
{
    int baseIndex = 4 * boneID;

    vec4 row0 = texelFetch(bones, baseIndex + 0, 0);
    vec4 row1 = texelFetch(bones, baseIndex + 1, 0);
    vec4 row2 = texelFetch(bones, baseIndex + 2, 0);
    vec4 row3 = texelFetch(bones, baseIndex + 3, 0);

    return transpose(mat4(row0, row1, row2, row3));
}

mat4 SkinMatrix(sampler1D bones, ivec4 boneIDs, vec4 weights)
{
    return weights.x * BoneMatrix(bones, boneIDs.x) +
           weights.y * BoneMatrix(bones, boneIDs.y) +
           weights.z * BoneMatrix(bones, boneIDs.z) +
           weights.w * BoneMatrix(bones, boneIDs.w);
}

#if defined(DECAL)
mat4 MatrixTransform(vec3 translation, vec4 quat, vec3 scale)
{
    float xx = quat.x * quat.x;
    float yy = quat.y * quat.y;
    float zz = quat.z * quat.z;
    float xy = quat.x * quat.y;
    float xz = quat.x * quat.z;
    float yz = quat.y * quat.z;
    float wx = quat.w * quat.x;
    float wy = quat.w * quat.y;
    float wz = quat.w * quat.z;

    return mat4(
        scale.x * (1.0 - 2.0 * (yy + zz)), scale.x * 2.0 * (xy + wz),         scale.x * 2.0 * (xz - wy),         0.0,
        scale.y * 2.0 * (xy - wz),         scale.y * (1.0 - 2.0 * (xx + zz)), scale.y * 2.0 * (yz + wx),         0.0,
        scale.z * 2.0 * (xz + wy),         scale.z * 2.0 * (yz - wx),         scale.z * (1.0 - 2.0 * (xx + yy)), 0.0,
        translation.x,                     translation.y,                     translation.z,                     1.0
    );
}
#endif

void BillboardFront(inout vec3 position, inout vec3 normal, inout vec3 tangent, vec3 center, mat4 invView)
{
    vec3 right = invView[0].xyz;
    vec3 up = invView[1].xyz;
    vec3 forward = invView[2].xyz;

    vec3 localPos = position - center;
    vec3 localNormal = normal;
    vec3 localTangent = tangent;
    
    position = center + localPos.x*right + localPos.y*up + localPos.z*forward;
    normal = localNormal.x*right + localNormal.y*up + localNormal.z*forward;
    tangent = localTangent.x*right + localTangent.y*up + localTangent.z*forward;
}

void BillboardYAxis(inout vec3 position, inout vec3 normal, inout vec3 tangent, vec3 center, mat4 invView)
{
    vec3 cameraPos = vec3(invView[3]);
    vec3 upVector = vec3(0, 1, 0);

    vec3 look = normalize(cameraPos - center);
    vec3 right = normalize(cross(upVector, look));
    vec3 front = normalize(cross(right, upVector));

    vec3 localPos = position - center;
    vec3 localNormal = normal;
    vec3 localTangent = tangent;

    position = center + localPos.x*right + localPos.y*upVector + localPos.z*front;
    normal = localNormal.x*right + localNormal.y*upVector + localNormal.z*front;
    tangent = localTangent.x*right + localTangent.y*upVector + localTangent.z*front;
}

// ================================
// User Override
// ================================

#include <user/scene.vert>

// ================================
// Main Function
// ================================

void main()
{
#if defined(MOTION_USER_PREVIOUS)
    SceneVertexPrevious();
    vec3 prevLocalPosition = POSITION;
    vec3 prevInstancePosition = INSTANCE_POSITION;
    vec4 prevInstanceRotation = INSTANCE_ROTATION;
    vec3 prevInstanceScale = INSTANCE_SCALE;
#endif // MOTION_USER_PREVIOUS

    SceneVertex();

#if defined(MOTION_USER_OFFSET)
    // The user changes to the instance are assumed the same as on the previous frame
    vec3 prevLocalPosition = POSITION;
    vec3 prevInstancePosition = iPrevPosition + (INSTANCE_POSITION - iPosition);
    vec4 prevInstanceRotation = M_QuatMul(M_QuatMul(INSTANCE_ROTATION, M_QuatConj(iRotation)), iPrevRotation);
    vec3 prevInstanceScale = iPrevScale * (INSTANCE_SCALE / iScale);
#elif defined(MOTION) && !defined(MOTION_USER_PREVIOUS)
    vec3 prevLocalPosition = POSITION;
    vec3 prevInstancePosition = iPrevPosition;
    vec4 prevInstanceRotation = iPrevRotation;
    vec3 prevInstanceScale = iPrevScale;
#endif

    vec3 billboardCenter = vec3(MATRIX_MODEL[3]);
    vec3 localPosition = POSITION;
    vec3 localNormal = NORMAL;
    vec3 localTangent = TANGENT.xyz;

#if !defined(DECAL)
    if (uSkinning)
    {
        mat4 sMatModel = SkinMatrix(uBoneMatricesTex, aBoneIndices, aBoneWeights);
        mat3 sMatNormal = mat3(transpose(inverse(sMatModel)));
        localPosition = vec3(sMatModel * vec4(localPosition, 1.0));
        localNormal = sMatNormal * localNormal;
        localTangent = sMatNormal * localTangent;
    }
#endif // !DECAL

    vec3 finalPosition = vec3(MATRIX_MODEL * vec4(localPosition, 1.0));
    vec3 finalNormal = MATRIX_NORMAL * localNormal;
    vec3 finalTangent = MATRIX_NORMAL * localTangent;
    vec4 finalColor = COLOR;

#if defined(DECAL)
    mat4 decalMatModel = MATRIX_MODEL;
#endif // DECAL

    if (uInstancing)
    {
        billboardCenter += INSTANCE_POSITION;
        finalPosition = finalPosition * INSTANCE_SCALE;
        finalPosition = M_QuatRotate(INSTANCE_ROTATION, finalPosition);
        finalPosition = finalPosition + INSTANCE_POSITION;
        finalNormal = M_QuatRotate(INSTANCE_ROTATION, finalNormal);
        finalTangent = M_QuatRotate(INSTANCE_ROTATION, finalTangent);
        finalColor *= INSTANCE_COLOR;

    #if defined(DECAL)
        mat4 iMatModel = MatrixTransform(INSTANCE_POSITION, INSTANCE_ROTATION, INSTANCE_SCALE);
        decalMatModel = iMatModel * decalMatModel;
    #endif // DECAL
    }

#if !defined(DECAL) 
    if (uBillboard == BILLBOARD_FRONT)
    {
        BillboardFront(finalPosition, finalNormal, finalTangent, billboardCenter, MATRIX_INV_VIEW);
    }
    else if (uBillboard == BILLBOARD_Y_AXIS)
    {
        BillboardYAxis(finalPosition, finalNormal, finalTangent, billboardCenter, MATRIX_INV_VIEW);
    }
#endif // !DECAL

    vec3 T = normalize(finalTangent);
    vec3 N = normalize(finalNormal);
    vec3 B = normalize(cross(N, T) * TANGENT.w);

    vPosition = finalPosition;
    vTexCoord = TEXCOORD;
    vTexCoord2 = TEXCOORD2;
    vEmission = EMISSION;
    vColor = finalColor;
    vTBN = mat3(T, B, N);

#if defined(GEOMETRY) || defined(FORWARD) || defined(UNLIT)
    vLinearDepth = -(uView.view * vec4(vPosition, 1.0)).z;
#endif // GEOMETRY || FORWARD || UNLIT

    gl_Position = MATRIX_VIEW_PROJECTION * vec4(vPosition, 1.0);

#if defined(DEPTH)
    // Clips what touches a spot or omni light, like the mesh of its bulb (w is 1 for directional lights)
    gl_ClipDistance[0] = gl_Position.w - 0.05;
#endif // DEPTH

#if defined(MOTION)
    // Same transformations with the previous model matrix, bones and instances
    vec3 prevPosition = prevLocalPosition;
    if (uSkinning) prevPosition = vec3(SkinMatrix(uPrevBoneMatricesTex, aBoneIndices, aBoneWeights) * vec4(prevPosition, 1.0));
    prevPosition = vec3(uMatPrevModel * vec4(prevPosition, 1.0));

    if (uInstancing)
    {
        prevPosition = M_QuatRotate(prevInstanceRotation, prevPosition * prevInstanceScale) + prevInstancePosition;
    }

    if (uBillboard != BILLBOARD_NONE)
    {
        vec3 prevCenter = vec3(uMatPrevModel[3]) + (uInstancing ? prevInstancePosition : vec3(0.0));
        vec3 n = vec3(0.0), t = vec3(0.0);
        if (uBillboard == BILLBOARD_FRONT) BillboardFront(prevPosition, n, t, prevCenter, MATRIX_INV_VIEW);
        else BillboardYAxis(prevPosition, n, t, prevCenter, MATRIX_INV_VIEW);
    }

    vClipPosition = uTemporal.viewProj * vec4(vPosition, 1.0);
    vPrevClipPosition = uTemporal.prevViewProj * vec4(prevPosition, 1.0);
#endif // MOTION

#if defined(DECAL)
    vDecalProjection = inverse(decalMatModel) * MATRIX_INV_VIEW;
    vDecalAxes[0] = normalize(decalMatModel[0].xyz);
    vDecalAxes[1] = normalize(decalMatModel[1].xyz);
    vDecalAxes[2] = normalize(decalMatModel[2].xyz);
#endif // DECAL
}
