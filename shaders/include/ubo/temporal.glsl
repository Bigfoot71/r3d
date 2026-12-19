/* temporal.glsl -- Temporal data structures and uniform block.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// Only uploaded when a temporal pass runs.
// The velocity is the motion in screen UV since the previous frame, without jitter.

struct Temporal {
    mat4 viewProj;      //< Unjittered
    mat4 prevViewProj;  //< Unjittered, of the previous frame
    mat4 invViewProj;   //< Jittered, reconstructs positions from the depth
    vec2 jitter;        //< In render pixels
};

layout(std140) uniform TemporalBlock {
    Temporal uTemporal;
};

/* Velocity between two clip space positions */
vec2 T_Velocity(vec4 clip, vec4 prevClip)
{
    return (clip.xy / clip.w - prevClip.xy / prevClip.w) * 0.5;
}
