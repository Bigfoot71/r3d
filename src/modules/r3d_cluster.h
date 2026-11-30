/* r3d_cluster.h -- Internal R3D light clustering module.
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
 * Local light lists stored in two buffer textures:
 *   - Cluster table (RG32UI): offset, unshadowed count | shadowed count << 16
 *     One entry per cluster and per ray-marching tile column
 *   - Index list (R16UI): light indices, unshadowed lights first
 */

/* Light list: 'count' unshadowed lights followed by 'shadowed' lights */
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

/* Builds the cluster grid of the current view, clears the previous lists (after r3d_light_upload()) */
void r3d_cluster_build(void);

/* Adds a flat list of the local lights touching a frustum, returns its id */
int r3d_cluster_add_list(const R3D_Frustum* frustum);

/* Returns a flat list, without shadowed lights if 'shadows' is false */
r3d_cluster_list_t r3d_cluster_get_list(int id, bool shadows);

/* Uploads the cluster table and the index list */
void r3d_cluster_upload(void);

/* Returns true if at least one local light is in the grid */
bool r3d_cluster_has_lights(void);

/* Returns the depth slices parameters of the grid */
r3d_cluster_slices_t r3d_cluster_slices(void);

/* Returns the buffer texture of the cluster table (RG32UI) */
GLuint r3d_cluster_table_texture(void);

/* Returns the buffer texture of the index list (R16UI) */
GLuint r3d_cluster_index_texture(void);

#endif // R3D_MODULE_CLUSTER_H
