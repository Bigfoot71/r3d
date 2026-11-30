/* smaa_edge_detection.vert -- SMAA blending weigths calculation pass
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#version 330 core

#define SMAA_INCLUDE_VS 1
#define SMAA_INCLUDE_PS 0

#include <wrap/smaa.glsl>

const vec2 positions[3] = vec2[]
(
    vec2(-1.0, -1.0),
    vec2( 3.0, -1.0),
    vec2(-1.0,  3.0)
);

noperspective out vec2 vTexCoord;
noperspective out vec2 vPixCoord;
noperspective out vec4 vOffset[3];

void main()
{
    gl_Position = vec4(positions[gl_VertexID], 1.0, 1.0);
    vTexCoord = ((gl_Position.xy * 0.5) + 0.5) * uFrame.uvScale;

    SMAABlendingWeightCalculationVS(vTexCoord, vPixCoord, vOffset);
}
