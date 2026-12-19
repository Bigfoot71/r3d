/* screen.frag -- Base of custom screen fragment shader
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

#include <ubo/temporal.glsl>
#include <ubo/frame.glsl>
#include <wrap/view.glsl>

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
uniform sampler2D uAlbedoTex;
uniform sampler2D uNormalTex;
uniform sampler2D uOrmTex;
uniform sampler2D uDepthTex;

uniform sampler2D uDepthStencilTex; //< Hardware depth, written when this pass presents into the final target
uniform sampler2D uVelocityTex;     //< Black when the velocity is not rendered

uniform vec2 uPassSize;     //< Size of the written region, scene or buffer
uniform vec2 uSceneSize;    //< Size of the scene region in uSceneTex, the output size after the scaling

// ================================
// Built-In: Constants
// ================================

#define CAMERA_POSITION         uView.position
#define MATRIX_VIEW             uView.view
#define MATRIX_INV_VIEW         uView.invView
#define MATRIX_PROJECTION       uView.proj
#define MATRIX_INV_PROJECTION   uView.invProj
#define MATRIX_VIEW_PROJECTION  uView.viewProj
#define PROJECTION_MODE         uView.projMode
#define NEAR_PLANE              uView.near
#define FAR_PLANE               uView.far
#define RESOLUTION              uPassSize
#define TEXEL_SIZE              (1.0 / uPassSize)
#define ASPECT                  uView.aspect

// ================================
// Built-In: Input Variables
// ================================

vec2 TEXCOORD = vec2(0.0);
ivec2 PIXCOORD = ivec2(0);
int FRAME_INDEX = 0;
int JITTER_INDEX = 0;
float TIME = 0.0;
float DELTA_TIME = 0.0;

// ================================
// Built-In: Output Variables
// ================================

vec4 COLOR = vec4(0.0);

// ================================
// User Callables
// ================================

// The scene is not always in a viewport target, so its region comes from uSceneSize, not uFrame

vec4 FetchColor(ivec2 pixCoord)
{
    return texelFetch(uSceneTex, clamp(pixCoord, ivec2(0), ivec2(uSceneSize) - 1), 0);
}

vec4 SampleColor(vec2 texCoord)
{
    vec2 size = vec2(textureSize(uSceneTex, 0));
    vec2 uv = clamp(texCoord * uSceneSize / size, 0.5 / size, (uSceneSize - 0.5) / size);
    return textureLod(uSceneTex, uv, 0.0);
}

vec3 FetchAlbedo(ivec2 pixCoord)
{
    return texelFetch(uAlbedoTex, pixCoord, 0).rgb;
}

vec3 SampleAlbedo(vec2 texCoord)
{
    return textureLod(uAlbedoTex, F_TexCoordClamped(uAlbedoTex, texCoord), 0.0).rgb;
}

vec4 FetchORM(ivec2 pixCoord)
{
    return texelFetch(uOrmTex, pixCoord, 0);
}

vec4 SampleORM(vec2 texCoord)
{
    return textureLod(uOrmTex, F_TexCoordClamped(uOrmTex, texCoord), 0.0);
}

float FetchDepth(ivec2 pixCoord)
{
    return texelFetch(uDepthTex, pixCoord, 0).r;
}

float SampleDepth(vec2 texCoord)
{
    return textureLod(uDepthTex, F_TexCoordClamped(uDepthTex, texCoord), 0.0).r;
}

float FetchDepth01(ivec2 pixCoord)
{
    float z = texelFetch(uDepthTex, pixCoord, 0).r;
    return clamp((z - uView.near) / (uView.far - uView.near), 0.0, 1.0);
}

float SampleDepth01(vec2 texCoord)
{
    float z = textureLod(uDepthTex, F_TexCoordClamped(uDepthTex, texCoord), 0.0).r;
    return clamp((z - uView.near) / (uView.far - uView.near), 0.0, 1.0);
}

bool IsSky(float depth)
{
    return depth >= uView.far;
}

bool IsSky(ivec2 pixCoord)
{
    return IsSky(FetchDepth(pixCoord));
}

bool IsSky(vec2 texCoord)
{
    return IsSky(SampleDepth(texCoord));
}

vec3 FetchPosition(ivec2 pixCoord)
{
    return V_GetViewPosition(uDepthTex, pixCoord);
}

vec3 SamplePosition(vec2 texCoord)
{
    return V_GetViewPosition(uDepthTex, texCoord);
}

vec3 FetchNormal(ivec2 pixCoord)
{
    return V_GetViewNormal(uNormalTex, pixCoord);
}

vec3 SampleNormal(vec2 texCoord)
{
    return V_GetViewNormal(uNormalTex, texCoord);
}

vec2 FetchVelocity(ivec2 pixCoord)
{
    ivec2 last = ivec2(F_RegionSize(uVelocityTex)) - 1;
    vec2 v = texelFetch(uVelocityTex, clamp(pixCoord, ivec2(0), last), 0).xy;
    if (v.x < 1e4) return v;

    vec2 texCoord = (vec2(pixCoord) + 0.5) / F_RegionSize(uDepthTex);
    vec4 P = vec4(V_GetWorldPosition(texCoord, FetchDepth(pixCoord)), 1.0);
    return T_Velocity(uTemporal.viewProj * P, uTemporal.prevViewProj * P);
}

vec2 SampleVelocity(vec2 texCoord)
{
    vec2 v = textureLod(uVelocityTex, F_TexCoordClamped(uVelocityTex, texCoord), 0.0).xy;
    if (v.x < 1e4) return v;

    vec4 P = vec4(V_GetWorldPosition(texCoord, SampleDepth(texCoord)), 1.0);
    return T_Velocity(uTemporal.viewProj * P, uTemporal.prevViewProj * P);
}

vec2 BufferSize(sampler2D buffer)
{
    return F_RegionSize(buffer);
}

vec4 FetchBuffer(sampler2D buffer, ivec2 pixCoord)
{
    ivec2 last = ivec2(F_RegionSize(buffer)) - 1;
    return texelFetch(buffer, clamp(pixCoord, ivec2(0), last), 0);
}

vec4 SampleBuffer(sampler2D buffer, vec2 texCoord)
{
    return textureLod(buffer, F_TexCoordClamped(buffer, texCoord), 0.0);
}

vec4 SampleBufferLod(sampler2D buffer, vec2 texCoord, float lod)
{
    // Clamped to the region of the coarsest level read
    int level = int(ceil(lod));
    vec2 size = vec2(textureSize(buffer, level));
    vec2 uv = F_TexCoord(buffer, texCoord);
    uv = clamp(uv, 0.5 / size, (F_RegionSize(buffer, level) - 0.5) / size);
    return textureLod(buffer, uv, lod);
}

// ================================
// Main Function
// ================================

#define fragment()

void main()
{
    TEXCOORD = vTexCoord;
    PIXCOORD = ivec2(vTexCoord * uPassSize);    //< Not gl_FragCoord, the pass can be offset in the final target
    FRAME_INDEX = uFrame.frameIndex;
    JITTER_INDEX = uFrame.jitterIndex;
    TIME = uFrame.time;
    DELTA_TIME = uFrame.deltaTime;

    fragment();

    FragColor = COLOR;

    // Only kept when the pass presents into the final target, so that raylib can draw on top
    ivec2 depthCoord = clamp(ivec2(vTexCoord * uFrame.screenSize), ivec2(0), ivec2(uFrame.screenSize) - 1);
    gl_FragDepth = texelFetch(uDepthStencilTex, depthCoord, 0).r;
}
