/* scene.vs -- Contains everything for custom user scene vertex shader
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// ================================
// Includes
// ================================

#include <lib/color.glsl>

// ================================
// Built-In: Constants
// ================================

#define MATRIX_MODEL    uMatModel
#define MATRIX_NORMAL   mat3(uMatNormal)

#if defined(DEPTH)
#   define MATRIX_INV_VIEW          uMatInvView
#   define MATRIX_VIEW_PROJECTION   uMatViewProj
#else
#   define MATRIX_INV_VIEW          uView.invView
#   define MATRIX_VIEW_PROJECTION   uView.viewProj
#endif

// ================================
// Built-In: In/Out Variables
// ================================

vec3 POSITION  = vec3(0.0);
vec2 TEXCOORD  = vec2(0.0);
vec2 TEXCOORD2 = vec2(0.0);
vec3 EMISSION  = vec3(0.0);
vec4 COLOR     = vec4(0.0);
vec4 TANGENT   = vec4(0.0);
vec3 NORMAL    = vec3(0.0);

vec3 INSTANCE_POSITION = vec3(0.0);
vec4 INSTANCE_ROTATION = vec4(0.0);
vec3 INSTANCE_SCALE    = vec3(0.0);
vec4 INSTANCE_COLOR    = vec4(0.0);
vec4 INSTANCE_CUSTOM   = vec4(0.0);

// ================================
// Built-In: Globals
// ================================

int FRAME_INDEX = 0;
float TIME = 0.0;

// ================================
// Internal Stage
// ================================

#define vertex()

void SceneVertexInputs(vec3 instancePosition, vec4 instanceRotation, vec3 instanceScale, int frameIndex, float time)
{
    INSTANCE_POSITION = instancePosition;
    INSTANCE_ROTATION = instanceRotation;
    INSTANCE_SCALE    = instanceScale;
    INSTANCE_COLOR    = C_SrgbToLinear(iColor);
    INSTANCE_CUSTOM   = iCustom;

    POSITION  = aPosition;
    TEXCOORD  = uTexCoordOffset + aTexCoord.xy * uTexCoordScale;
    TEXCOORD2 = aTexCoord.zw;
    EMISSION  = uEmissionColor * uEmissionEnergy;
    COLOR     = C_SrgbToLinear(aColor) * uAlbedoColor;
    TANGENT   = aTangent;
    NORMAL    = aNormal;

    FRAME_INDEX = frameIndex;
    TIME        = time;
}

void SceneVertex()
{
    SceneVertexInputs(iPosition, iRotation, iScale, uFrame.frameIndex, uFrame.time);
    vertex();
}

#if defined(MOTION_USER_PREVIOUS)
/* User stage with the inputs of the previous frame */
void SceneVertexPrevious()
{
    SceneVertexInputs(iPrevPosition, iPrevRotation, iPrevScale, uFrame.frameIndex - 1, uFrame.time - uFrame.deltaTime);
    vertex();
}
#endif // MOTION_USER_PREVIOUS
