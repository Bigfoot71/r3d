/* r3d_render.h -- Internal R3D render module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_RENDER_H
#define R3D_MODULE_RENDER_H

#include <r3d/r3d_instance.h>
#include <r3d/r3d_material.h>
#include <r3d/r3d_frustum.h>
#include <r3d/r3d_decal.h>
#include <r3d/r3d_mesh.h>
#include <stdint.h>
#include <glad.h>

#include "../common/r3d_array.h"

// ========================================
// HELPER MACROS
// ========================================

/*
 * Iterates over the calls of a render list that passed the last r3d_render_cull().
 * 'continue' skips to the next call.
 */
#define R3D_RENDER_FOR_EACH(call, list)                                                 \
    for (size_t _i = 0; _i < R3D_MOD_RENDER.lists[list].count; _i++)                    \
        for (const r3d_render_call_t* call = r3d_render_list_get((list), _i);           \
             call != NULL; call = NULL)

// ========================================
// MODULE ENUMS
// ========================================

/* Type of a draw call, used for tagged-union */
typedef enum {
    R3D_RENDER_CALL_MESH,
    R3D_RENDER_CALL_DECAL
} r3d_render_call_enum_t;

/* Render lists, hybrid transparency calls are in both opaque and blend lists */
typedef enum {
    R3D_RENDER_LIST_OPAQUE,
    R3D_RENDER_LIST_BLEND,
    R3D_RENDER_LIST_DECAL,
    R3D_RENDER_LIST_COUNT,
} r3d_render_list_enum_t;

// ========================================
// MODULE STRUCTS
// ========================================

/*
 * Shared state of the draw calls pushed after it.
 * Culled by its OBB (a zero OBB is never culled), then by its calls bounds when it
 * has several non-skinned and non-instanced calls.
 */
typedef struct {
    Matrix transform;               //< Model transformation matrix
    R3D_OrientedBox obb;            //< Oriented bounding box of all drawables of the group
    GLuint skinTexture;             //< Texture that contains the bone matrices (0 if non-skinned)
    R3D_InstanceBuffer instances;   //< Instance buffer to use
    int instanceOffset;             //< Offset to the first instance
    int instanceCount;              //< Number of instances
    int motion;                     //< Temporal object of the previous transform, 0 if none
    // Set by r3d_render_group_push()
    int cluster;                    //< Innermost cluster, -1 if none
    int firstCall;
    int callCount;
    bool callBounds;                //< Calls bounds computed for this frame
} r3d_render_group_t;

/* Draw call of a mesh */
typedef struct {
    R3D_Material material;
    R3D_Mesh instance;
} r3d_render_call_mesh_t;

/* Draw call of a decal */
typedef struct {
    R3D_Decal instance;
} r3d_render_call_decal_t;

/* Draw call, transform and instancing are stored in its group */
typedef struct {
    r3d_render_call_enum_t type;
    union {
        r3d_render_call_mesh_t mesh;
        r3d_render_call_decal_t decal;
    };
    int group;                      //< Set by r3d_render_call_push()
} r3d_render_call_t;

// ========================================
// MODULE STATE
// ========================================

/* Read only outside of the module, exposed for inlined iteration */
extern struct r3d_mod_render {
    R3D_ARRAY(r3d_render_call_t) calls;
    R3D_ARRAY(r3d_render_group_t) groups;
    R3D_ARRAY(uint8_t) visible;                     //< Per call, result of the last r3d_render_cull()
    R3D_ARRAY(int) lists[R3D_RENDER_LIST_COUNT];    //< Call indices
} R3D_MOD_RENDER;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_render_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_render_quit(void);

/* Clears all draw calls, groups and clusters for the next frame */
void r3d_render_clear(void);

/*
 * Begins a cluster, nested in the active one if any.
 * Groups pushed until the matching r3d_render_cluster_end() belong to it.
 * A culled cluster culls all its groups and sub-clusters at once.
 */
void r3d_render_cluster_begin(BoundingBox aabb);

/* Ends the active cluster, returns false if there is none */
bool r3d_render_cluster_end(void);

/* Returns true if a cluster is still active */
bool r3d_render_cluster_active(void);

/* Pushes a group, the following draw calls belong to it */
void r3d_render_group_push(const r3d_render_group_t* group);

/* Pushes a draw call in the last pushed group */
void r3d_render_call_push(const r3d_render_call_t* call);

/* Computes the visibility of all calls for a frustum, read by R3D_RENDER_FOR_EACH */
void r3d_render_cull(const R3D_Frustum* frustum);

/*
 * Sorts all the calls of the lists, to render several views from the same position:
 * opaque front to back by material, blend back to front, decals by material.
 */
void r3d_render_sort(Vector3 viewPosition);

/*
 * Same sort, but first removes the calls culled by the last r3d_render_cull() from the lists.
 * The removed calls are gone for the following culls, call it after the other views.
 */
void r3d_render_sort_visible(Vector3 viewPosition);

/* Issues the draw call, instanced if its group has instances (global VAO must be bound) */
void r3d_render_draw(const r3d_render_call_t* call);

/* Same, also binds the previous position, rotation and scale buffers of the instances (attributes 7 to 9) */
void r3d_render_draw_motion(const r3d_render_call_t* call, const GLuint* prevInstances);

// ----------------------------------------
// INLINE QUERIES
// ----------------------------------------

/* Returns the call at 'index' of a list, NULL if culled */
static inline const r3d_render_call_t* r3d_render_list_get(r3d_render_list_enum_t list, size_t index)
{
    int call = R3D_MOD_RENDER.lists[list].data[index];
    return R3D_MOD_RENDER.visible.data[call] ? &R3D_MOD_RENDER.calls.data[call] : NULL;
}

/* Returns the group of a draw call */
static inline const r3d_render_group_t* r3d_render_get_group(const r3d_render_call_t* call)
{
    return &R3D_MOD_RENDER.groups.data[call->group];
}

/* Returns true if the group draws instances */
static inline bool r3d_render_has_instances(const r3d_render_group_t* group)
{
    return (group->instances.capacity > 0) && (group->instanceCount > 0);
}

/* Returns true if the list is not empty */
static inline bool r3d_render_has_list(r3d_render_list_enum_t list)
{
    return R3D_MOD_RENDER.lists[list].count > 0;
}

#endif // R3D_MODULE_RENDER_H
