/* r3d_shadow.h -- Internal R3D shadow module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_SHADOW_H
#define R3D_MODULE_SHADOW_H

#include <r3d/r3d_lighting.h>
#include <r3d/r3d_frustum.h>
#include <stdbool.h>
#include <raylib.h>
#include <stdint.h>
#include <glad.h>

/*
 * All the shadow maps share an atlas, an array of depth pages split into square tiles.
 * Directional and spot lights use one tile, omni lights one per face.
 *
 * What lives where:
 *   - State: kept between frames for each loaded shadow map (see r3d_shadow_load()).
 *   - Entries: shadow maps pushed with a light during the frame.
 *   - Jobs: tiles to render in this frame.
 *
 * An update stays pending until the tile can light something visible.
 */

// ========================================
// CONSTANTS
// ========================================

#define R3D_SHADOW_MAX_TEXELS 8     //< Maximum number of texels of a shadow in the cluster data

// ========================================
// TYPES
// ========================================

typedef struct {
    R3D_Frustum frustum;    //< Culls the casters, without near plane since they are clamped on it
    Matrix viewProj;
    R3D_Layer cullMask;
    uint32_t handle;
    int face;
} r3d_shadow_job_t;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_shadow_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_shadow_quit(void);

/* Reserves the tiles of a shadow map, 'size' is rounded up to a power of two. Returns its handle, 0 on failure */
uint32_t r3d_shadow_load(R3D_LightType type, int* size);

/* Releases the tiles of a shadow map */
void r3d_shadow_unload(uint32_t handle);

/* Returns true if the handle is loaded for this type of light */
bool r3d_shadow_is_valid(uint32_t handle, R3D_LightType type);

/* Removes all the entries and jobs of the frame */
void r3d_shadow_clear(void);

/* Adds the shadow of a light to the frame, the handle must be valid. Returns its entry, -1 if there is nothing to see */
int r3d_shadow_push(const R3D_Light* light, const R3D_ShadowMap* map, bool update);

/* Creates the jobs of the pending tiles seen by the view or by a probe captured in this frame */
void r3d_shadow_prepare(void);

/*
 * Replaces the jobs by the ones of the directional lights, fitted around a point instead
 * of the camera. Returns false if there is nothing to render.
 */
bool r3d_shadow_fit_dir(Vector3 center);

/* Returns the number of texels of an entry in the cluster data */
int r3d_shadow_texel_count(int entry);

/* Writes the texels of an entry */
void r3d_shadow_write_texels(int entry, float* texels);

/* Returns the jobs of the frame */
const r3d_shadow_job_t* r3d_shadow_jobs(int* count);

/* Binds and clears the tile of a job as framebuffer */
void r3d_shadow_bind(const r3d_shadow_job_t* job);

/* Returns the texture array of the atlas, 0 if no shadow map was ever loaded */
GLuint r3d_shadow_texture(void);

#endif // R3D_MODULE_SHADOW_H
