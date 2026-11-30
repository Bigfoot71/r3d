/* r3d_cluster.c -- Internal R3D light clustering module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_cluster.h"

#include <r3d_config.h>
#include <raymath.h>
#include <string.h>
#include <stdint.h>
#include <float.h>
#include <math.h>

#include "../common/r3d_helper.h"
#include "../common/r3d_list.h"
#include "../common/r3d_math.h"
#include "../r3d_core_state.h"
#include "./r3d_light.h"

// ========================================
// MODULE STATE
// ========================================

/* Visible local light, in view space with 'z' as positive depth */
typedef struct {
    int index;                      //< GPU light index
    int x0, x1, y0, y1;             //< Tile range
    float z0, z1;                   //< Depth range
    Vector3 center;
    float radius;
} cluster_light_t;

/* View space bounds of the cells, per slice for X and Y since perspective cells widen with depth */
typedef struct {
    float z0[R3D_CLUSTER_Z], z1[R3D_CLUSTER_Z];
    float x0[R3D_CLUSTER_Z][R3D_CLUSTER_X], x1[R3D_CLUSTER_Z][R3D_CLUSTER_X];
    float y0[R3D_CLUSTER_Z][R3D_CLUSTER_Y], y1[R3D_CLUSTER_Z][R3D_CLUSTER_Y];
} cluster_bounds_t;

/* Growable array of 'T' */
#define ARRAY(T) struct { T* data; size_t count, capacity; }

#define TABLE_SIZE (R3D_CLUSTER_COUNT + R3D_CLUSTER_COLUMNS)

static struct {
    uint32_t table[TABLE_SIZE * 2];
    uint32_t counts[TABLE_SIZE];
    uint32_t shadowed[TABLE_SIZE];
    cluster_bounds_t bounds;
    r3d_list_t* lights;             //< list<cluster_light_t>
    r3d_list_t* lists;              //< list<r3d_cluster_list_t>
    ARRAY(uint32_t) pairs;          //< table entry << 16 | light index
    ARRAY(uint16_t) indices;
    r3d_cluster_slices_t slices;
    GLuint tableBuffer, tableTexture;
    GLuint indexBuffer, indexTexture;
    int maxIndices;
    bool hasLights;
} G;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

/* Ensures room for 'extra' more elements */
#define ARRAY_RESERVE(a, extra) array_reserve((void**)&(a).data, &(a).capacity, (a).count + (extra), sizeof(*(a).data))

static void array_reserve(void** data, size_t* capacity, size_t needed, size_t elemSize)
{
    if (needed <= *capacity) return;
    size_t newCapacity = R3D_MAX(needed, *capacity * 2);
    *data = r3d_realloc(*data, newCapacity * elemSize);
    *capacity = newCapacity;
}

static void create_buffer_texture(GLuint* buffer, GLuint* texture, GLenum format)
{
    glGenBuffers(1, buffer);
    glBindBuffer(GL_TEXTURE_BUFFER, *buffer);
    glBufferData(GL_TEXTURE_BUFFER, 16, NULL, GL_STREAM_DRAW);

    glGenTextures(1, texture);
    glBindTexture(GL_TEXTURE_BUFFER, *texture);
    glTexBuffer(GL_TEXTURE_BUFFER, format, *buffer);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
}

static void upload_buffer(GLuint buffer, const void* data, size_t size)
{
    glBindBuffer(GL_TEXTURE_BUFFER, buffer);
    glBufferData(GL_TEXTURE_BUFFER, R3D_MAX(size, 16), NULL, GL_STREAM_DRAW);
    if (size > 0) glBufferSubData(GL_TEXTURE_BUFFER, 0, size, data);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
}

static bool light_is_shadowed(int index)
{
    const r3d_light_counts_t* c = r3d_light_counts();
    return index >= c->dir + c->local - c->localShadowed;
}

/* Projected extent of a sphere on one axis, 'f' is the depth and 'p' the projection scale */
static void sphere_axis_extent(float c, float f, float r, float p, float* ndcMin, float* ndcMax)
{
    float L2 = c * c + f * f;
    float r2 = r * r;

    // Origin inside the circle -> spans the full angular range on this axis
    if (L2 <= r2)
    {
        *ndcMin = -1.0f;
        *ndcMax = +1.0f;
        return;
    }

    // Tangent length from origin to the circle
    float D = sqrtf(L2 - r2);

    // tan(theta +- alpha) via angle-sum identity (trig free)
    // Denominator sign = forward/backward side; if non-positive, the tangent
    // points sideways/behind -> snap to the edge matching the numerator's sign
    float numMin = c * D - f * r;
    float denMin = f * D + c * r;
    *ndcMin = (denMin > 0.0f) ? R3D_MAX(p * (numMin / denMin), -1.0f) : ((numMin > 0.0f) ? +1.0f : -1.0f);

    float numMax = c * D + f * r;
    float denMax = f * D - c * r;
    *ndcMax = (denMax > 0.0f) ? R3D_MIN(p * (numMax / denMax), +1.0f) : ((numMax > 0.0f) ? +1.0f : -1.0f);
}

/* Screen rectangle of a view space sphere in NDC, false if off-screen */
static bool sphere_screen_ndc(Vector3 c, float r, bool ortho, Vector2* ndcMin, Vector2* ndcMax)
{
    const Matrix* proj = &R3D.viewState.proj;

    if (ortho)
    {
        ndcMin->x = (c.x - r) * proj->m0 + proj->m12;
        ndcMax->x = (c.x + r) * proj->m0 + proj->m12;
        ndcMin->y = (c.y - r) * proj->m5 + proj->m13;
        ndcMax->y = (c.y + r) * proj->m5 + proj->m13;
    }
    else
    {
        sphere_axis_extent(c.x, c.z, r, proj->m0, &ndcMin->x, &ndcMax->x);
        sphere_axis_extent(c.y, c.z, r, proj->m5, &ndcMin->y, &ndcMax->y);
    }

    return ndcMin->x <= 1.0f && ndcMax->x >= -1.0f && ndcMin->y <= 1.0f && ndcMax->y >= -1.0f;
}

static int ndc_to_tile(float ndc, int count)
{
    int tile = (int)floorf((ndc * 0.5f + 0.5f) * count);
    return R3D_CLAMP(tile, 0, count - 1);
}

static int depth_to_slice(float depth)
{
    float f = G.slices.log ? logf(depth) : depth;
    int slice = (int)floorf(f * G.slices.scale + G.slices.bias);
    return R3D_CLAMP(slice, 0, R3D_CLUSTER_Z - 1);
}

/* Gathers the visible local lights, returns false if none */
static bool gather_lights(bool ortho, float near, float far)
{
    R3D_LIST_CLEAR(G.lights);

    const r3d_light_counts_t* counts = r3d_light_counts();
    int end = R3D_MIN(counts->dir + counts->local, UINT16_MAX + 1);

    for (int i = counts->dir; i < end; i++)
    {
        const r3d_light_data_t* light = r3d_light_get(i);
        Vector3 center = light->volume.center;
        float radius = light->volume.radius;

        if (!R3D_FrustumIntersectsSphere(&R3D.viewState.frustum, center, radius)) continue;

        Vector3 c = r3d_vector3_transform(center, &R3D.viewState.view);
        c.z = -c.z;

        float z0 = R3D_MAX(c.z - radius, near);
        float z1 = R3D_MIN(c.z + radius, far);
        if (z0 >= z1) continue;

        Vector2 ndcMin, ndcMax;
        if (!sphere_screen_ndc(c, radius, ortho, &ndcMin, &ndcMax)) continue;

        cluster_light_t cl = {
            .index = i,
            .x0 = ndc_to_tile(ndcMin.x, R3D_CLUSTER_X),
            .x1 = ndc_to_tile(ndcMax.x, R3D_CLUSTER_X),
            .y0 = ndc_to_tile(ndcMin.y, R3D_CLUSTER_Y),
            .y1 = ndc_to_tile(ndcMax.y, R3D_CLUSTER_Y),
            .z0 = z0, .z1 = z1,
            .center = c,
            .radius = radius,
        };

        R3D_LIST_PUSH(G.lights, cl);
    }

    return !R3D_LIST_EMPTY(G.lights);
}

/* Fits the depth slices to the depth range of the visible lights */
static void setup_slices(bool ortho)
{
    float zMin = FLT_MAX, zMax = 0.0f;

    R3D_LIST_FOR_EACH(G.lights, cluster_light_t, cl)
    {
        zMin = R3D_MIN(zMin, cl->z0);
        zMax = R3D_MAX(zMax, cl->z1);
    }

    if (ortho)
    {
        G.slices.log = false;
        G.slices.scale = R3D_CLUSTER_Z / R3D_MAX(zMax - zMin, 1e-4f);
        G.slices.bias = -zMin * G.slices.scale;
    }
    else
    {
        G.slices.log = true;
        G.slices.scale = R3D_CLUSTER_Z / R3D_MAX(logf(zMax / zMin), 1e-4f);
        G.slices.bias = -logf(zMin) * G.slices.scale;
    }
}

/* View space bounds of one axis of a cell, 'n0' and 'n1' its NDC edges */
static void cell_axis_bounds(float n0, float n1, float z0, float z1, float invProj, float offset, bool ortho, float* lo, float* hi)
{
    if (ortho)
    {
        *lo = (n0 - offset) * invProj;
        *hi = (n1 - offset) * invProj;
    }
    else
    {
        // Perspective, 'view = ndc * depth / proj' at both depths of the slice
        *lo = R3D_MIN(n0 * z0, n0 * z1) * invProj;
        *hi = R3D_MAX(n1 * z0, n1 * z1) * invProj;
    }
}

static void setup_bounds(bool ortho)
{
    const Matrix* proj = &R3D.viewState.proj;
    cluster_bounds_t* b = &G.bounds;

    for (int z = 0; z < R3D_CLUSTER_Z; z++)
    {
        float f0 = (z - G.slices.bias) / G.slices.scale;
        float f1 = (z + 1 - G.slices.bias) / G.slices.scale;
        b->z0[z] = G.slices.log ? expf(f0) : f0;
        b->z1[z] = G.slices.log ? expf(f1) : f1;

        for (int x = 0; x < R3D_CLUSTER_X; x++)
        {
            float n0 = -1.0f + 2.0f * x / R3D_CLUSTER_X;
            float n1 = -1.0f + 2.0f * (x + 1) / R3D_CLUSTER_X;
            cell_axis_bounds(n0, n1, b->z0[z], b->z1[z], 1.0f / proj->m0, proj->m12, ortho, &b->x0[z][x], &b->x1[z][x]);
        }

        for (int y = 0; y < R3D_CLUSTER_Y; y++)
        {
            float n0 = -1.0f + 2.0f * y / R3D_CLUSTER_Y;
            float n1 = -1.0f + 2.0f * (y + 1) / R3D_CLUSTER_Y;
            cell_axis_bounds(n0, n1, b->z0[z], b->z1[z], 1.0f / proj->m5, proj->m13, ortho, &b->y0[z][y], &b->y1[z][y]);
        }
    }
}

/* Squared distance from 'v' to the range [lo, hi] */
static inline float range_dist2(float v, float lo, float hi)
{
    float d = R3D_MAX(R3D_MAX(lo - v, v - hi), 0.0f);
    return d * d;
}

/* Collects the (cluster, light) pairs in light order, the sphere test is done axis by axis */
static void collect_pairs(void)
{
    const cluster_bounds_t* b = &G.bounds;
    G.pairs.count = 0;

    R3D_LIST_FOR_EACH(G.lights, cluster_light_t, cl)
    {
        int s0 = depth_to_slice(cl->z0);
        int s1 = depth_to_slice(cl->z1);
        size_t columns = (size_t)(cl->y1 - cl->y0 + 1) * (cl->x1 - cl->x0 + 1);
        size_t cells = (size_t)(s1 - s0 + 2) * columns;

        if (G.pairs.count + cells > (size_t)G.maxIndices) break;
        ARRAY_RESERVE(G.pairs, cells);

        Vector3 c = cl->center;
        float r2 = cl->radius * cl->radius;

        for (int y = cl->y0; y <= cl->y1; y++)
        {
            for (int x = cl->x0; x <= cl->x1; x++)
            {
                uint32_t column = (uint32_t)(R3D_CLUSTER_COUNT + x + R3D_CLUSTER_X * y);
                G.pairs.data[G.pairs.count++] = (column << 16) | (uint32_t)cl->index;
            }
        }

        for (int z = s0; z <= s1; z++)
        {
            float dz2 = range_dist2(c.z, b->z0[z], b->z1[z]);
            if (dz2 > r2) continue;

            for (int y = cl->y0; y <= cl->y1; y++)
            {
                float dzy2 = dz2 + range_dist2(c.y, b->y0[z][y], b->y1[z][y]);
                if (dzy2 > r2) continue;

                uint32_t row = (uint32_t)(R3D_CLUSTER_X * (y + R3D_CLUSTER_Y * z));

                for (int x = cl->x0; x <= cl->x1; x++)
                {
                    if (dzy2 + range_dist2(c.x, b->x0[z][x], b->x1[z][x]) > r2) continue;
                    G.pairs.data[G.pairs.count++] = ((row + x) << 16) | (uint32_t)cl->index;
                }
            }
        }
    }
}

/* Counting sort of the pairs into the cluster lists, stable so lights without shadow come first */
static void fill_clusters(void)
{
    memset(G.counts, 0, sizeof(G.counts));
    memset(G.shadowed, 0, sizeof(G.shadowed));

    const r3d_light_counts_t* lc = r3d_light_counts();
    uint32_t firstShadowed = (uint32_t)(lc->dir + lc->local - lc->localShadowed);

    for (size_t i = 0; i < G.pairs.count; i++)
    {
        uint32_t cluster = G.pairs.data[i] >> 16;
        G.counts[cluster]++;
        G.shadowed[cluster] += (G.pairs.data[i] & 0xFFFF) >= firstShadowed;
    }

    uint32_t offset = 0;
    for (int i = 0; i < TABLE_SIZE; i++)
    {
        uint32_t count = G.counts[i];
        G.table[2 * i + 0] = offset;
        G.table[2 * i + 1] = (count - G.shadowed[i]) | (G.shadowed[i] << 16);
        G.counts[i] = offset; // Becomes the write cursor
        offset += count;
    }

    G.indices.count = 0;
    ARRAY_RESERVE(G.indices, offset);
    G.indices.count = offset;

    for (size_t i = 0; i < G.pairs.count; i++)
    {
        uint32_t pair = G.pairs.data[i];
        G.indices.data[G.counts[pair >> 16]++] = (uint16_t)(pair & 0xFFFF);
    }
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_cluster_init(void)
{
    memset(&G, 0, sizeof(G));

    G.lights = R3D_LIST_CREATE(cluster_light_t, 256);
    G.lists  = R3D_LIST_CREATE(r3d_cluster_list_t, 64);

    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &G.maxIndices);

    create_buffer_texture(&G.tableBuffer, &G.tableTexture, GL_RG32UI);
    create_buffer_texture(&G.indexBuffer, &G.indexTexture, GL_R16UI);

    return true;
}

void r3d_cluster_quit(void)
{
    R3D_LIST_DESTROY(G.lights);
    R3D_LIST_DESTROY(G.lists);
    r3d_free(G.pairs.data);
    r3d_free(G.indices.data);

    glDeleteTextures(1, &G.tableTexture);
    glDeleteTextures(1, &G.indexTexture);
    glDeleteBuffers(1, &G.tableBuffer);
    glDeleteBuffers(1, &G.indexBuffer);
}

void r3d_cluster_build(void)
{
    G.indices.count = 0;
    R3D_LIST_CLEAR(G.lists);

    bool ortho = (R3D.viewState.camera.projection == R3D_PROJECTION_ORTHOGRAPHIC);
    float near = (float)R3D.viewState.camera.nearPlane;
    float far = (float)R3D.viewState.camera.farPlane;

    G.hasLights = gather_lights(ortho, near, far);

    if (!G.hasLights)
    {
        memset(G.table, 0, sizeof(G.table));
        G.slices = (r3d_cluster_slices_t) {.scale = 0.0f, .bias = -1.0f};
        return;
    }

    setup_slices(ortho);
    setup_bounds(ortho);
    collect_pairs();
    fill_clusters();
}

int r3d_cluster_add_list(const R3D_Frustum* frustum)
{
    const r3d_light_counts_t* counts = r3d_light_counts();
    int end = R3D_MIN(counts->dir + counts->local, UINT16_MAX + 1);

    r3d_cluster_list_t list = {.offset = (int)G.indices.count};
    ARRAY_RESERVE(G.indices, end - counts->dir);

    for (int i = counts->dir; i < end; i++)
    {
        if (G.indices.count >= (size_t)G.maxIndices) break;

        const r3d_light_data_t* light = r3d_light_get(i);
        if (!R3D_FrustumIntersectsSphere(frustum, light->volume.center, light->volume.radius)) continue;

        G.indices.data[G.indices.count++] = (uint16_t)i;

        if (light_is_shadowed(i)) list.shadowed++;
        else list.count++;
    }

    R3D_LIST_PUSH(G.lists, list);
    return (int)R3D_LIST_LENGTH(G.lists) - 1;
}

r3d_cluster_list_t r3d_cluster_get_list(int id, bool shadows)
{
    r3d_cluster_list_t list = R3D_LIST_GET(G.lists, r3d_cluster_list_t, id);
    if (!shadows)
    {
        list.count += list.shadowed;
        list.shadowed = 0;
    }
    return list;
}

void r3d_cluster_upload(void)
{
    upload_buffer(G.tableBuffer, G.table, sizeof(G.table));
    upload_buffer(G.indexBuffer, G.indices.data, G.indices.count * sizeof(uint16_t));
}

bool r3d_cluster_has_lights(void)
{
    return G.hasLights;
}

r3d_cluster_slices_t r3d_cluster_slices(void)
{
    return G.slices;
}

GLuint r3d_cluster_table_texture(void)
{
    return G.tableTexture;
}

GLuint r3d_cluster_index_texture(void)
{
    return G.indexTexture;
}
