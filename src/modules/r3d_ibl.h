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
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_ibl_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_ibl_quit(void);

/* Reserves what the components of the flags need, with undefined content. Returns a null map if there is no room */
R3D_AmbientMap r3d_ibl_acquire(R3D_AmbientFlags flags);

/* Releases what the map has reserved */
void r3d_ibl_release(R3D_AmbientMap map);

/* Binds the row of an irradiance as framebuffer, one pixel per texel */
void r3d_ibl_bind_irradiance(int row);

/* Binds a face of a prefiltered cubemap as framebuffer */
void r3d_ibl_bind_prefilter(int layer, int face, int level);

/* Returns the 2D texture of all the irradiances, 0 if none was ever needed */
GLuint r3d_ibl_irradiance_texture(void);

/* Returns the cubemap array of the prefiltered maps, 0 if none was ever needed */
GLuint r3d_ibl_prefilter_texture(void);

/* Returns the number of mip levels of the prefiltered maps */
int r3d_ibl_prefilter_levels(void);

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
