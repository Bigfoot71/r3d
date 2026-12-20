/* r3d_ibl.h -- Internal R3D image based lighting module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_IBL_H
#define R3D_MODULE_IBL_H

#include <r3d/r3d_ambient_map.h>
#include <stdbool.h>
#include <glad.h>

/*
 * Storage of the image based lighting, shared by the ambient maps and the probes.
 * Each kind of map is a cubemap array, created and extended when layers are needed.
 * R3D_AmbientMap refers to the layers by their index + 1, 0 if it doesn't have the map.
 */

// ========================================
// MODULE ENUMS
// ========================================

typedef enum {
    R3D_IBL_MAP_IRRADIANCE,
    R3D_IBL_MAP_PREFILTER,
    R3D_IBL_MAP_COUNT,
} r3d_ibl_map_t;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_ibl_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_ibl_quit(void);

/* Reserves a layer for each map of the flags, their content is undefined. Returns a null map if there is no room */
R3D_AmbientMap r3d_ibl_acquire(R3D_AmbientFlags flags);

/* Releases the layers of the maps */
void r3d_ibl_release(R3D_AmbientMap map);

/* Binds a face of a layer as framebuffer */
void r3d_ibl_bind_fbo(r3d_ibl_map_t map, int layer, int face, int level);

/* Returns the cubemap array of a kind of map, 0 if no layer was ever needed */
GLuint r3d_ibl_texture(r3d_ibl_map_t map);

/* Returns the number of mip levels of a kind of map */
int r3d_ibl_levels(r3d_ibl_map_t map);

/* Reserves a cubemap to capture the scene, reuses the released ones */
int r3d_ibl_capture_acquire(void);

/* Releases a capture cubemap */
void r3d_ibl_capture_release(int capture);

/* Binds a face of a capture as framebuffer, cleared to black */
void r3d_ibl_capture_bind_fbo(int capture, int face);

/* Generates the mip chain of a capture once its faces are rendered, returns its texture */
GLuint r3d_ibl_capture_resolve(int capture);

/* Returns the face size of the captures */
int r3d_ibl_capture_size(void);

#endif // R3D_MODULE_IBL_H
