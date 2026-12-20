/* r3d_cluster.h -- Internal R3D clustering module, for local lights and probes.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_CLUSTER_H
#define R3D_MODULE_CLUSTER_H

#include <r3d/r3d_frustum.h>
#include <stdbool.h>
#include <glad.h>

// ========================================
// CONSTANTS
// ========================================

#define R3D_CLUSTER_X       16
#define R3D_CLUSTER_Y       9
#define R3D_CLUSTER_Z       24
#define R3D_CLUSTER_COUNT   (R3D_CLUSTER_X * R3D_CLUSTER_Y * R3D_CLUSTER_Z)
#define R3D_CLUSTER_COLUMNS (R3D_CLUSTER_X * R3D_CLUSTER_Y)

// ========================================
// TYPES
// ========================================

/*
 * The lights and probes are read by the shaders through three buffer textures:
 *   - Data (RGBA32F): parameters of the lights, shadows and probes
 *   - Cluster table (RG32UI): offset, count (unshadowed count | shadowed count << 16 for the lights)
 *     One entry per cluster for each grid, and one per ray-marching tile column for the lights
 *   - Index list (R16UI): indices of the lights (unshadowed first) and probes (by priority)
 */

/* The depth slices of a grid are fitted to its content, so each kind has its own */
typedef enum {
    R3D_CLUSTER_GRID_LIGHT,
    R3D_CLUSTER_GRID_PROBE,
    R3D_CLUSTER_GRID_COUNT,
} r3d_cluster_grid_t;

/* Index list: for the lights, 'count' unshadowed ones followed by 'shadowed' ones */
typedef struct {
    int offset;
    int count;
    int shadowed;
} r3d_cluster_list_t;

/* Linear depth slice: (log(depth) or depth) * scale + bias */
typedef struct {
    float scale;
    float bias;
    bool log;
} r3d_cluster_slices_t;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_cluster_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_cluster_quit(void);

/* Returns the floats of a texel range of the data for writing, grown if needed */
float* r3d_cluster_data(int texel, int count);

/* Returns the number of texels in the data */
int r3d_cluster_data_size(void);

/* Returns the maximum number of texels in the data */
int r3d_cluster_data_max_size(void);

/* Empties the data */
void r3d_cluster_data_clear(void);

/* Uploads the data */
void r3d_cluster_data_upload(void);

/* Replaces all the lists by the grids of the current view (after the lights and probes are prepared) */
void r3d_cluster_build(void);

/* Removes all the lists, to add flat ones */
void r3d_cluster_clear_lists(void);

/* Adds a flat list of the local lights touching a frustum, returns its id */
int r3d_cluster_add_light_list(const R3D_Frustum* frustum);

/* Adds a flat list of the captured probes touching a frustum, returns its id. 'excluded' is a handle, 0 if none */
int r3d_cluster_add_probe_list(const R3D_Frustum* frustum, uint32_t excluded);

/* Returns a flat list, without shadowed lights if 'shadows' is false */
r3d_cluster_list_t r3d_cluster_get_list(int id, bool shadows);

/* Uploads the grids (only after a build) and the lists */
void r3d_cluster_upload(void);

/* Returns true if a grid has at least one visible light or probe */
bool r3d_cluster_is_active(r3d_cluster_grid_t grid);

/* Returns the depth slices parameters of a grid */
r3d_cluster_slices_t r3d_cluster_slices(r3d_cluster_grid_t grid);

/* Returns the first entry of a grid in the cluster table */
int r3d_cluster_table_offset(r3d_cluster_grid_t grid);

/* Returns the buffer texture of the data (RGBA32F) */
GLuint r3d_cluster_data_texture(void);

/* Returns the buffer texture of the cluster table (RG32UI) */
GLuint r3d_cluster_table_texture(void);

/* Returns the buffer texture of the index list (R16UI) */
GLuint r3d_cluster_index_texture(void);

#endif // R3D_MODULE_CLUSTER_H
