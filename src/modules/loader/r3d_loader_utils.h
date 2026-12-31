/* r3d_loader_utils.h -- Internal R3D helpers for the model formats
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_LOADER_UTILS_H
#define R3D_LOADER_UTILS_H

#include <r3d/r3d_vertex.h>
#include <raylib.h>
#include <stddef.h>

// ========================================
// MODULE FUNCTIONS
// ========================================

/*
 * Returns the path of a file referenced by a model, null if the model comes from memory.
 * To be released with r3d_free().
 */
char* r3d_loader_resolve_path(const char* modelPath, const char* path, size_t pathLen);

/*
 * Same as strtod(), but independent of the locale and without null terminator.
 * Returns the position after the number, or 'text' if there is none.
 */
const char* r3d_loader_parse_number(const char* text, const char* end, double* value);

/* Same as atof(), but independent of the locale */
double r3d_loader_atof(const char* text);

/* Copies a name, or creates one if it is null or empty (e.g. "mesh_3") */
void r3d_loader_copy_name(char* dst, size_t dstSize, const char* name, const char* fallback, int index);

/* Converts normalized components to a color, without changing the color space */
Color r3d_loader_color(float r, float g, float b, float a);

/* Same thing, but converts the components from linear to sRGB */
Color r3d_loader_linear_color(float r, float g, float b, float a);

/* Stores the 4 largest influences in a vertex */
void r3d_loader_set_weights(R3D_Vertex* vertex, const int* bones, const float* weights, int count);

#endif // R3D_LOADER_UTILS_H
