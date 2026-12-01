/* r3d_geometry.h -- Internal R3D geometry module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_GEOMETRY_H
#define R3D_MODULE_GEOMETRY_H

#include <stdbool.h>
#include <glad.h>

// ========================================
// HELPER MACROS
// ========================================

/* Draws a fullscreen triangle (3 vertices, no attributes used) */
#define R3D_GEOMETRY_SCREEN()   r3d_geometry_draw_shape(R3D_GEOMETRY_SHAPE_SCREEN)

/* Draws a centered quad of size 1.0 */
#define R3D_GEOMETRY_QUAD()     r3d_geometry_draw_shape(R3D_GEOMETRY_SHAPE_QUAD)

/* Draws a centered cube of size 1.0 */
#define R3D_GEOMETRY_CUBE()     r3d_geometry_draw_shape(R3D_GEOMETRY_SHAPE_CUBE)

// ========================================
// MODULE ENUMS
// ========================================

/* Global buffers, the vertex buffer stores R3D_Vertex and the index buffer GLuint */
typedef enum {
    R3D_GEOMETRY_VERTICES,
    R3D_GEOMETRY_INDICES,
    R3D_GEOMETRY_BUFFER_COUNT
} r3d_geometry_buffer_t;

/* Built-in shapes */
typedef enum {
    R3D_GEOMETRY_SHAPE_SCREEN,
    R3D_GEOMETRY_SHAPE_QUAD,
    R3D_GEOMETRY_SHAPE_CUBE,
    R3D_GEOMETRY_SHAPE_COUNT
} r3d_geometry_shape_enum_t;

// ========================================
// MODULE STRUCTS
// ========================================

/* Interval [offset, offset+count) in a global buffer */
typedef struct {
    int offset;
    int count;
} r3d_geometry_range_t;

/* Ranges of a drawable, 'indices.count == 0' means non-indexed */
typedef struct {
    r3d_geometry_range_t vertices;
    r3d_geometry_range_t indices;
} r3d_geometry_shape_t;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_geometry_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_geometry_quit(void);

/* Allocates 'count' elements, reuses a free block when possible, grows the buffer otherwise */
bool r3d_geometry_alloc(r3d_geometry_buffer_t buffer, int count, int* outOffset);

/*
 * Resizes an allocation, updating '*offset' and '*count'.
 * Shrinks in place, grows in place when possible, otherwise relocates
 * (copying the existing data if 'keepData' is true).
 */
bool r3d_geometry_realloc(r3d_geometry_buffer_t buffer, int* offset, int* count, int newCount, bool keepData);

/* Releases an allocation, adjacent free blocks are merged */
void r3d_geometry_free(r3d_geometry_buffer_t buffer, int offset, int count);

/* Uploads 'count' elements at 'offset', inside an existing allocation */
void r3d_geometry_upload(r3d_geometry_buffer_t buffer, int offset, const void* data, int count);

/* Binds the global VAO, required before any draw */
void r3d_geometry_bind(void);

/* Returns the ranges of a built-in shape */
r3d_geometry_shape_t r3d_geometry_get_shape(r3d_geometry_shape_enum_t shape);

/* Draws ranges of the global buffers, instanced if 'instanceCount' > 0 */
void r3d_geometry_draw(GLenum primitive, r3d_geometry_shape_t ranges, int instanceCount);

/* Draws a built-in shape */
void r3d_geometry_draw_shape(r3d_geometry_shape_enum_t shape);

#endif // R3D_MODULE_GEOMETRY_H
