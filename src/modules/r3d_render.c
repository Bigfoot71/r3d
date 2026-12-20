/* r3d_render.c -- Internal R3D render module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_render.h"

#include <r3d_config.h>
#include <raymath.h>
#include <stdlib.h>
#include <string.h>
#include <glad.h>

#include "../common/r3d_helper.h"
#include "../common/r3d_hash.h"
#include "../common/r3d_math.h"
#include "../r3d_core_state.h"
#include "./r3d_geometry.h"

// ========================================
// MODULE CONSTANTS
// ========================================

static const GLenum INSTANCE_FORMAT_GL_TYPE[R3D_INSTANCE_FORMAT_COUNT] = {
    [R3D_INSTANCE_FORMAT_FLOAT32] = GL_FLOAT,
    [R3D_INSTANCE_FORMAT_FLOAT16] = GL_HALF_FLOAT,
    [R3D_INSTANCE_FORMAT_UNORM16] = GL_UNSIGNED_SHORT,
    [R3D_INSTANCE_FORMAT_SNORM16] = GL_SHORT,
    [R3D_INSTANCE_FORMAT_UNORM8]  = GL_UNSIGNED_BYTE,
    [R3D_INSTANCE_FORMAT_SNORM8]  = GL_BYTE,
};

static const GLboolean INSTANCE_FORMAT_NORMALIZED[R3D_INSTANCE_FORMAT_COUNT] = {
    [R3D_INSTANCE_FORMAT_FLOAT32] = GL_FALSE,
    [R3D_INSTANCE_FORMAT_FLOAT16] = GL_FALSE,
    [R3D_INSTANCE_FORMAT_UNORM16] = GL_TRUE,
    [R3D_INSTANCE_FORMAT_SNORM16] = GL_TRUE,
    [R3D_INSTANCE_FORMAT_UNORM8]  = GL_TRUE,
    [R3D_INSTANCE_FORMAT_SNORM8]  = GL_TRUE,
};

static const int INSTANCE_ATTRIBUTE_COMPONENTS[R3D_INSTANCE_ATTRIBUTE_COUNT] = {
    /* POSITION */  3,
    /* ROTATION */  4,
    /* SCALE    */  3,
    /* COLOR    */  4,
    /* CUSTOM   */  4,
};

static const int INSTANCE_FORMAT_SIZE[R3D_INSTANCE_FORMAT_COUNT] = {
    [R3D_INSTANCE_FORMAT_FLOAT32] = 4,
    [R3D_INSTANCE_FORMAT_FLOAT16] = 2,
    [R3D_INSTANCE_FORMAT_UNORM16] = 2,
    [R3D_INSTANCE_FORMAT_SNORM16] = 2,
    [R3D_INSTANCE_FORMAT_UNORM8]  = 1,
    [R3D_INSTANCE_FORMAT_SNORM8]  = 1,
};

// ========================================
// MODULE STATE
// ========================================

struct r3d_mod_render R3D_MOD_RENDER;

/* Clusters are stored in push order, parents before their children */
typedef struct {
    BoundingBox aabb;               //< A zero AABB is never culled
    int parent;
    bool visible;
} render_cluster_t;

/* Sorted by key, then sub key, then call index for a deterministic order */
typedef struct {
    uint64_t key;
    uint32_t sub;
    int call;
} render_sort_t;

/* Instance attributes currently bound on the global VAO */
typedef struct {
    GLuint buffers[R3D_INSTANCE_ATTRIBUTE_COUNT];
    R3D_InstanceLayout layout;
    int offset;
} render_instance_state_t;

static struct {
    R3D_ARRAY(render_cluster_t) clusters;
    R3D_ARRAY(R3D_OrientedBox) bounds;      //< Per call, valid when its group has 'callBounds'
    R3D_ARRAY(render_sort_t) sort;
    render_instance_state_t instanceState;
    render_instance_state_t prevInstanceState;  //< Previous position, rotation and scale (7 to 9)
    int activeCluster;
} G;

// ========================================
// INTERNAL CULLING FUNCTIONS
// ========================================

static inline bool is_aabb_visible(const R3D_Frustum* frustum, const BoundingBox* aabb)
{
    static const BoundingBox ZERO = {0};
    if (memcmp(aabb, &ZERO, sizeof(ZERO)) == 0) return true;
    return R3D_FrustumIntersectsBoundingBox(frustum, *aabb);
}

static inline bool is_obb_visible(const R3D_Frustum* frustum, const R3D_OrientedBox* obb)
{
    static const R3D_OrientedBox ZERO = {0};
    if (memcmp(obb, &ZERO, sizeof(ZERO)) == 0) return true;
    return R3D_FrustumIntersectsOrientedBox(frustum, *obb);
}

/* Groups whose calls are culled individually */
static inline bool has_call_culling(const r3d_render_group_t* group)
{
    return (group->callCount > 1) && (group->skinTexture == 0) && !r3d_render_has_instances(group);
}

static void compute_call_bounds(r3d_render_group_t* group)
{
    static const BoundingBox ZERO = {0};

    for (int i = 0; i < group->callCount; i++)
    {
        int index = group->firstCall + i;
        const r3d_render_call_t* call = &R3D_MOD_RENDER.calls.data[index];

        BoundingBox aabb = (call->type == R3D_RENDER_CALL_MESH) ? call->mesh.instance.aabb : R3D_AABB_UNIT;

        G.bounds.data[index] = (memcmp(&aabb, &ZERO, sizeof(ZERO)) != 0)
            ? R3D_GetOrientedBox(aabb, group->transform)
            : (R3D_OrientedBox) {0};
    }

    group->callBounds = true;
}

// ========================================
// INTERNAL SORTING FUNCTIONS
// ========================================

static inline uint32_t float_key(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits; // monotonic for positive floats
}

static inline uint64_t priority_key(int priority)
{
    return (uint64_t)((uint32_t)priority ^ 0x80000000u) << 32;
}

/* Shader hash in the high bits to group the calls by program first */
static uint32_t material_key(const r3d_render_call_t* call)
{
    struct {
        GLuint textures[4];
        R3D_DepthState depth;
        R3D_StencilState stencil;
        int unlit, blend, cull, transparency, billboard;
    } state;

    memset(&state, 0, sizeof(state));

    const void* shader = NULL;

    if (call->type == R3D_RENDER_CALL_MESH)
    {
        const R3D_Material* m = &call->mesh.material;
        shader = m->shader;
        state.textures[0] = m->albedo.texture.id;
        state.textures[1] = m->normal.texture.id;
        state.textures[2] = m->orm.texture.id;
        state.textures[3] = m->emission.texture.id;
        state.depth = m->depth;
        state.stencil = m->stencil;
        state.unlit = m->unlit;
        state.blend = m->blendMode;
        state.cull = m->cullMode;
        state.transparency = m->transparencyMode;
        state.billboard = m->billboardMode;
    }
    else
    {
        const R3D_Decal* d = &call->decal.instance;
        shader = d->shader;
        state.textures[0] = d->albedo.texture.id;
        state.textures[1] = d->normal.texture.id;
        state.textures[2] = d->orm.texture.id;
        state.textures[3] = d->emission.texture.id;
    }

    uint32_t shaderHash = r3d_hash_fnv1a_32(&shader, sizeof(shader));
    uint32_t stateHash = r3d_hash_fnv1a_32(&state, sizeof(state));

    return (shaderHash & 0xFFFF0000u) | (stateHash >> 16);
}

static float center_distance(const r3d_render_call_t* call, const r3d_render_group_t* group, Vector3 viewPos)
{
    const BoundingBox* aabb = &call->mesh.instance.aabb;
    Vector3 center = Vector3Scale(Vector3Add(aabb->min, aabb->max), 0.5f);
    return Vector3DistanceSqr(viewPos, Vector3Transform(center, group->transform));
}

static float farthest_distance(const r3d_render_call_t* call, const r3d_render_group_t* group, Vector3 viewPos)
{
    const BoundingBox* aabb = &call->mesh.instance.aabb;
    float maxDist = 0.0f;

    for (int i = 0; i < 8; i++)
    {
        Vector3 corner = {
            (i & 1) ? aabb->max.x : aabb->min.x,
            (i & 2) ? aabb->max.y : aabb->min.y,
            (i & 4) ? aabb->max.z : aabb->min.z
        };
        float dist = Vector3DistanceSqr(viewPos, Vector3Transform(corner, group->transform));
        maxDist = R3D_MAX(maxDist, dist);
    }

    return maxDist;
}

/*
 * Opaque: priority, material, then front to back
 * Blend: priority, then back to front
 * Decal: priority, then material
 * Instanced calls have no meaningful distance, they come first at equal key
 */
static render_sort_t make_sort_entry(r3d_render_list_enum_t list, int index, Vector3 viewPos)
{
    const r3d_render_call_t* call = &R3D_MOD_RENDER.calls.data[index];
    const r3d_render_group_t* group = r3d_render_get_group(call);
    bool instanced = r3d_render_has_instances(group);

    int priority = (call->type == R3D_RENDER_CALL_MESH) ? call->mesh.material.priority : 0;
    render_sort_t entry = {.key = priority_key(priority), .call = index};

    switch (list)
    {
    case R3D_RENDER_LIST_OPAQUE:
        entry.key |= material_key(call);
        entry.sub = instanced ? 0 : float_key(center_distance(call, group, viewPos));
        break;
    case R3D_RENDER_LIST_BLEND:
        entry.sub = instanced ? 0 : ~float_key(farthest_distance(call, group, viewPos));
        break;
    case R3D_RENDER_LIST_DECAL:
        entry.key |= material_key(call);
        break;
    default:
        break;
    }

    return entry;
}

static int compare_sort(const void* a, const void* b)
{
    const render_sort_t* x = a;
    const render_sort_t* y = b;

    if (x->key != y->key) return (x->key < y->key) ? -1 : 1;
    if (x->sub != y->sub) return (x->sub < y->sub) ? -1 : 1;
    return (x->call > y->call) - (x->call < y->call);
}

/* Sorts the calls of a list, only the visible ones if 'visible' is set, returns their number */
static size_t sort_list(r3d_render_list_enum_t list, const uint8_t* visible, Vector3 viewPosition)
{
    int* calls = R3D_MOD_RENDER.lists[list].data;
    size_t count = R3D_MOD_RENDER.lists[list].count;

    G.sort.count = 0;
    R3D_ARRAY_RESERVE(G.sort, count);

    for (size_t i = 0; i < count; i++)
    {
        if (visible != NULL && !visible[calls[i]]) continue;
        G.sort.data[G.sort.count++] = make_sort_entry(list, calls[i], viewPosition);
    }

    qsort(G.sort.data, G.sort.count, sizeof(render_sort_t), compare_sort);

    for (size_t i = 0; i < G.sort.count; i++)
    {
        calls[i] = G.sort.data[i].call;
    }

    return G.sort.count;
}

// ========================================
// INTERNAL DRAW FUNCTIONS
// ========================================

static GLenum gl_primitive(R3D_PrimitiveType primitive)
{
    switch (primitive)
    {
    case R3D_PRIMITIVE_POINTS:          return GL_POINTS;
    case R3D_PRIMITIVE_LINES:           return GL_LINES;
    case R3D_PRIMITIVE_LINE_STRIP:      return GL_LINE_STRIP;
    case R3D_PRIMITIVE_LINE_LOOP:       return GL_LINE_LOOP;
    case R3D_PRIMITIVE_TRIANGLES:       return GL_TRIANGLES;
    case R3D_PRIMITIVE_TRIANGLE_STRIP:  return GL_TRIANGLE_STRIP;
    case R3D_PRIMITIVE_TRIANGLE_FAN:    return GL_TRIANGLE_FAN;
    default: break;
    }

    return GL_TRIANGLES;
}

/* Binds 'count' instance attributes from 'firstAttrib', skipped if already bound */
static void bind_instance_attribs(render_instance_state_t* state, GLuint firstAttrib, int count,
                                  const GLuint* buffers, R3D_InstanceLayout layout, int offset)
{
    if (offset == state->offset &&
        memcmp(buffers, state->buffers, count * sizeof(GLuint)) == 0 &&
        memcmp(&layout, &state->layout, sizeof(layout)) == 0)
    {
        return;
    }

    memcpy(state->buffers, buffers, count * sizeof(GLuint));
    state->layout = layout;
    state->offset = offset;

    for (int i = 0; i < count; i++)
    {
        GLuint attrib = firstAttrib + i;

        if (!R3D_BIT_ANY(layout.flags, 1u << i))
        {
            glDisableVertexAttribArray(attrib);
            continue;
        }

        R3D_InstanceFormat format = layout.formats[i];

        if (format < 0 || format >= R3D_INSTANCE_FORMAT_COUNT)
        {
            glDisableVertexAttribArray(attrib);
            R3D_TRACELOG(LOG_WARNING, "Invalid instance format (attribute=%d, format=%d)", i, format);
            continue;
        }

        int components = INSTANCE_ATTRIBUTE_COMPONENTS[i];
        int stride = components * INSTANCE_FORMAT_SIZE[format];

        glBindBuffer(GL_ARRAY_BUFFER, buffers[i]);
        glEnableVertexAttribArray(attrib);
        glVertexAttribPointer(
            attrib, components,
            INSTANCE_FORMAT_GL_TYPE[format],
            INSTANCE_FORMAT_NORMALIZED[format],
            stride, (void*)((size_t)offset * stride)
        );
    }
}

static void bind_instances(const r3d_render_group_t* group)
{
    bind_instance_attribs(&G.instanceState, 10, R3D_INSTANCE_ATTRIBUTE_COUNT,
                          group->instances.buffers, group->instances.layout, group->instanceOffset);
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_render_init(void)
{
    memset(&R3D_MOD_RENDER, 0, sizeof(R3D_MOD_RENDER));
    memset(&G, 0, sizeof(G));

    int cap = R3D_HINT(R3D_HINT_DRAW_CALL_CAPACITY);

    R3D_ARRAY_RESERVE(R3D_MOD_RENDER.calls, cap);
    R3D_ARRAY_RESERVE(R3D_MOD_RENDER.groups, cap);
    R3D_ARRAY_RESERVE(R3D_MOD_RENDER.visible, cap);
    for (int i = 0; i < R3D_RENDER_LIST_COUNT; i++)
    {
        R3D_ARRAY_RESERVE(R3D_MOD_RENDER.lists[i], cap);
    }

    G.activeCluster = -1;

    return true;
}

void r3d_render_quit(void)
{
    R3D_ARRAY_FREE(R3D_MOD_RENDER.calls);
    R3D_ARRAY_FREE(R3D_MOD_RENDER.groups);
    R3D_ARRAY_FREE(R3D_MOD_RENDER.visible);
    for (int i = 0; i < R3D_RENDER_LIST_COUNT; i++)
    {
        R3D_ARRAY_FREE(R3D_MOD_RENDER.lists[i]);
    }

    R3D_ARRAY_FREE(G.clusters);
    R3D_ARRAY_FREE(G.bounds);
    R3D_ARRAY_FREE(G.sort);
}

void r3d_render_clear(void)
{
    R3D_MOD_RENDER.calls.count = 0;
    R3D_MOD_RENDER.groups.count = 0;
    R3D_MOD_RENDER.visible.count = 0;
    for (int i = 0; i < R3D_RENDER_LIST_COUNT; i++)
    {
        R3D_MOD_RENDER.lists[i].count = 0;
    }

    G.clusters.count = 0;
    G.activeCluster = -1;

    // Instance buffers may have been deleted and their names reused
    memset(&G.instanceState, 0, sizeof(G.instanceState));
    memset(&G.prevInstanceState, 0, sizeof(G.prevInstanceState));
}

void r3d_render_cluster_begin(BoundingBox aabb)
{
    render_cluster_t cluster = {
        .aabb = aabb,
        .parent = G.activeCluster,
    };

    G.activeCluster = (int)G.clusters.count;
    R3D_ARRAY_PUSH(G.clusters, cluster);
}

bool r3d_render_cluster_end(void)
{
    if (G.activeCluster < 0) return false;
    G.activeCluster = G.clusters.data[G.activeCluster].parent;
    return true;
}

bool r3d_render_cluster_active(void)
{
    return G.activeCluster >= 0;
}

void r3d_render_group_push(const r3d_render_group_t* group)
{
    R3D_ARRAY_RESERVE(R3D_MOD_RENDER.groups, 1);

    r3d_render_group_t* g = &R3D_MOD_RENDER.groups.data[R3D_MOD_RENDER.groups.count++];
    *g = *group;
    g->cluster = G.activeCluster;
    g->firstCall = (int)R3D_MOD_RENDER.calls.count;
    g->callCount = 0;
    g->callBounds = false;
}

void r3d_render_call_push(const r3d_render_call_t* call)
{
    R3D_ASSERT(R3D_MOD_RENDER.groups.count > 0);

    int groupIndex = (int)R3D_MOD_RENDER.groups.count - 1;
    r3d_render_group_t* group = &R3D_MOD_RENDER.groups.data[groupIndex];
    group->callCount++;

    int callIndex = (int)R3D_MOD_RENDER.calls.count;
    R3D_ARRAY_RESERVE(R3D_MOD_RENDER.calls, 1);
    r3d_render_call_t* c = &R3D_MOD_RENDER.calls.data[R3D_MOD_RENDER.calls.count++];
    *c = *call;
    c->group = groupIndex;

    if (call->type == R3D_RENDER_CALL_DECAL)
    {
        R3D_ARRAY_PUSH(R3D_MOD_RENDER.lists[R3D_RENDER_LIST_DECAL], callIndex);
        return;
    }

    R3D_TransparencyMode mode = call->mesh.material.transparencyMode;

    if (mode == R3D_TRANSPARENCY_OPAQUE || mode == R3D_TRANSPARENCY_HYBRID)
    {
        R3D_ARRAY_PUSH(R3D_MOD_RENDER.lists[R3D_RENDER_LIST_OPAQUE], callIndex);
    }

    if (mode == R3D_TRANSPARENCY_BLEND || mode == R3D_TRANSPARENCY_HYBRID)
    {
        R3D_ARRAY_PUSH(R3D_MOD_RENDER.lists[R3D_RENDER_LIST_BLEND], callIndex);
    }
}

void r3d_render_cull(const R3D_Frustum* frustum)
{
    size_t numCalls = R3D_MOD_RENDER.calls.count;

    // Resized without clearing, call bounds stay valid between culls
    R3D_MOD_RENDER.visible.count = G.bounds.count = 0;
    R3D_ARRAY_RESERVE(R3D_MOD_RENDER.visible, numCalls);
    R3D_ARRAY_RESERVE(G.bounds, numCalls);
    R3D_MOD_RENDER.visible.count = G.bounds.count = numCalls;

    render_cluster_t* clusters = G.clusters.data;
    uint8_t* visible = R3D_MOD_RENDER.visible.data;

    // Parents come first, a child is tested only if its parent is visible
    for (size_t i = 0; i < G.clusters.count; i++)
    {
        render_cluster_t* cluster = &clusters[i];
        bool parentVisible = (cluster->parent < 0) || clusters[cluster->parent].visible;
        cluster->visible = parentVisible && is_aabb_visible(frustum, &cluster->aabb);
    }

    for (size_t i = 0; i < R3D_MOD_RENDER.groups.count; i++)
    {
        r3d_render_group_t* group = &R3D_MOD_RENDER.groups.data[i];
        uint8_t* out = &visible[group->firstCall];

        bool groupVisible =
            ((group->cluster < 0) || clusters[group->cluster].visible) &&
            is_obb_visible(frustum, &group->obb);

        if (!groupVisible || !has_call_culling(group))
        {
            memset(out, groupVisible, group->callCount);
            continue;
        }

        if (!group->callBounds)
        {
            compute_call_bounds(group);
        }

        const R3D_OrientedBox* bounds = &G.bounds.data[group->firstCall];
        for (int j = 0; j < group->callCount; j++)
        {
            out[j] = is_obb_visible(frustum, &bounds[j]);
        }
    }
}

void r3d_render_sort(Vector3 viewPosition)
{
    for (int l = 0; l < R3D_RENDER_LIST_COUNT; l++)
    {
        sort_list(l, NULL, viewPosition);
    }
}

void r3d_render_sort_visible(Vector3 viewPosition)
{
    for (int l = 0; l < R3D_RENDER_LIST_COUNT; l++)
    {
        R3D_MOD_RENDER.lists[l].count = sort_list(l, R3D_MOD_RENDER.visible.data, viewPosition);
    }
}

void r3d_render_draw(const r3d_render_call_t* call)
{
    const r3d_render_group_t* group = r3d_render_get_group(call);

    GLenum primitive = GL_TRIANGLES;
    r3d_geometry_shape_t ranges;

    if (call->type == R3D_RENDER_CALL_MESH)
    {
        const R3D_Mesh* mesh = &call->mesh.instance;
        primitive = gl_primitive(mesh->primitiveType);
        ranges.vertices = (r3d_geometry_range_t) {mesh->vertexOffset, mesh->vertexCount};
        ranges.indices = (r3d_geometry_range_t) {mesh->indexOffset, mesh->indexCount};
    }
    else
    {
        ranges = r3d_geometry_get_shape(R3D_GEOMETRY_SHAPE_CUBE);
    }

    int instanceCount = 0;

    // Instance attributes stay enabled after the draw, non-instanced shaders don't read them
    if (r3d_render_has_instances(group))
    {
        bind_instances(group);
        instanceCount = group->instanceCount;
    }

    r3d_geometry_draw(primitive, ranges, instanceCount);
}

void r3d_render_draw_motion(const r3d_render_call_t* call, const GLuint* prevInstances)
{
    const r3d_render_group_t* group = r3d_render_get_group(call);

    if (prevInstances != NULL && r3d_render_has_instances(group))
    {
        bind_instance_attribs(&G.prevInstanceState, 7, 3, prevInstances, group->instances.layout, group->instanceOffset);
    }

    r3d_render_draw(call);
}
