/* r3d_pass.h -- Common R3D Passes
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_COMMON_PASS_H
#define R3D_COMMON_PASS_H

#include <r3d/r3d_ambient_map.h>
#include <raylib.h>
#include <glad.h>

// ========================================
// COMMON ENVIRONMENT GENERATION
// ========================================

/* Filters a cubemap with mipmaps into each map that the ambient map has */
void r3d_pass_prepare_ambient_map(R3D_AmbientMap map, GLuint srcCubemap, int srcSize);

#endif // R3D_COMMON_PASS_H
