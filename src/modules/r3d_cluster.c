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
#include "../common/r3d_array.h"
#include "../common/r3d_math.h"
#include "../common/r3d_gl.h"

#include "../r3d_core_state.h"
#include "./r3d_light.h"
#include "./r3d_probe.h"

// ========================================
// MODULE STATE
// ========================================

/* Visible light or probe, in view space with 'z' as positive depth */
typedef struct {
    int index;                      //< GPU index
    int x0, x1, y0, y1;             //< Tile range
    float z0, z1;                   //< Depth range
    Vector3 center;
    float radius;                   //< Distance to the cells touched, 0 for a box
    Vector3 extent;                 //< Half size of the view aligned box, 0 for a sphere
    enum {SPHERE, CONE, BOX} shape;
    Vector3 apex, axis;             //< Cone apex and unit axis
    float cosAngle2, sinAngle;      //< Outer half angle of the cone, squared cosine
    float range;
    Vector3 boxAxes[3];             //< Unit axes of the box
    float boxExtents[3];
} cluster_item_t;

/* View space bounds of the cells, per slice for X and Y since perspective cells widen with depth */
typedef struct {
    float z0[R3D_CLUSTER_Z], z1[R3D_CLUSTER_Z];
    float x0[R3D_CLUSTER_Z][R3D_CLUSTER_X], x1[R3D_CLUSTER_Z][R3D_CLUSTER_X];
    float y0[R3D_CLUSTER_Z][R3D_CLUSTER_Y], y1[R3D_CLUSTER_Z][R3D_CLUSTER_Y];
    float radius[R3D_CLUSTER_Z][R3D_CLUSTER_Y][R3D_CLUSTER_X];  //< Bounding sphere of the cells, centered on their box
} cluster_bounds_t;

#define TABLE_SIZE (R3D_CLUSTER_COUNT + R3D_CLUSTER_COLUMNS)

static struct {
    uint32_t table[R3D_CLUSTER_GRID_COUNT * TABLE_SIZE * 2];
    uint32_t counts[TABLE_SIZE];
    uint32_t shadowed[TABLE_SIZE];
    cluster_bounds_t bounds;
    R3D_ARRAY(cluster_item_t) items;
    R3D_ARRAY(r3d_cluster_list_t) lists;
    R3D_ARRAY(uint32_t) pairs;         //< table entry << 16 | index
    R3D_ARRAY(uint16_t) indices;
    R3D_ARRAY(float) data;
    struct {
        r3d_cluster_slices_t slices;
        bool active;                   //< At least one visible item
    } grids[R3D_CLUSTER_GRID_COUNT];
    r3d_gl_stream_texture_t dataTex;   //< RGBA32F
    r3d_gl_stream_texture_t tableTex;  //< RG32UI
    r3d_gl_stream_texture_t indexTex;  //< R16UI
    int maxTexels;                     //< GL_MAX_TEXTURE_BUFFER_SIZE
    bool built;                        //< The table must be uploaded
} G;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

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
    // Denominator = depth of the tangent; if non-positive, the tangent points sideways
    // or behind and the visible part of the circle reaches that edge of the screen
    float numMin = c * D - f * r;
    float denMin = f * D + c * r;
    *ndcMin = (denMin > 0.0f) ? R3D_MAX(p * (numMin / denMin), -1.0f) : -1.0f;

    float numMax = c * D + f * r;
    float denMax = f * D - c * r;
    *ndcMax = (denMax > 0.0f) ? R3D_MIN(p * (numMax / denMax), +1.0f) : +1.0f;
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

static int depth_to_slice(const r3d_cluster_slices_t* slices, float depth)
{
    float f = slices->log ? logf(depth) : depth;
    int slice = (int)floorf(f * slices->scale + slices->bias);
    return R3D_CLAMP(slice, 0, R3D_CLUSTER_Z - 1);
}

/* Range of positive depths and tiles covered by the bounding sphere of an item, false if off-screen */
static bool set_item_range(cluster_item_t* item, float radius, float zExtent)
{
    const R3D_Camera* camera = &R3D.viewState.camera;
    bool ortho = (camera->projection == R3D_PROJECTION_ORTHOGRAPHIC);

    item->z0 = R3D_MAX(item->center.z - zExtent, (float)camera->nearPlane);
    item->z1 = R3D_MIN(item->center.z + zExtent, (float)camera->farPlane);
    if (item->z0 >= item->z1) return false;

    Vector2 ndcMin, ndcMax;
    if (!sphere_screen_ndc(item->center, radius, ortho, &ndcMin, &ndcMax)) return false;

    item->x0 = ndc_to_tile(ndcMin.x, R3D_CLUSTER_X);
    item->x1 = ndc_to_tile(ndcMax.x, R3D_CLUSTER_X);
    item->y0 = ndc_to_tile(ndcMin.y, R3D_CLUSTER_Y);
    item->y1 = ndc_to_tile(ndcMax.y, R3D_CLUSTER_Y);

    return true;
}

static Vector3 to_view(Vector3 point)
{
    Vector3 v = r3d_vector3_transform(point, &R3D.viewState.view);
    v.z = -v.z;
    return v;
}

static Vector3 to_view_direction(Vector3 direction)
{
    Vector3 v = r3d_vector3_transform_linear(direction, &R3D.viewState.view);
    v.z = -v.z;
    return v;
}

/* Gathers the visible local lights */
static void gather_lights(void)
{
    G.items.count = 0;

    const r3d_light_counts_t* counts = r3d_light_counts();
    int end = R3D_MIN(counts->dir + counts->local, UINT16_MAX + 1);

    for (int i = counts->dir; i < end; i++)
    {
        const r3d_light_data_t* light = r3d_light_get(i);
        float radius = light->volume.radius;

        if (!R3D_FrustumIntersectsSphere(&R3D.viewState.frustum, light->volume.center, radius)) continue;

        cluster_item_t item = {.index = i, .center = to_view(light->volume.center), .radius = radius, .shape = SPHERE};
        if (!set_item_range(&item, radius, radius)) continue;

        // Wronski's cone test is only valid for half angles below 90 degrees
        if (light->type == R3D_LIGHT_SPOT && light->outerCutOff > 0.0f)
        {
            item.shape = CONE;
            item.apex = to_view(light->position);
            item.axis = to_view_direction(light->direction);
            item.cosAngle2 = light->outerCutOff * light->outerCutOff;
            item.sinAngle = sqrtf(1.0f - light->outerCutOff * light->outerCutOff);
            item.range = light->range;
        }

        R3D_ARRAY_PUSH(G.items, item);
    }
}

/* Gathers the visible probes */
static void gather_probes(void)
{
    G.items.count = 0;

    int count = 0;
    const r3d_probe_entry_t* entries = r3d_probe_entries(&count);

    for (int i = 0; i < count; i++)
    {
        const R3D_OrientedBox* box = &entries[i].influence;

        if (!r3d_probe_is_captured(entries[i].handle)) continue;
        if (!R3D_FrustumIntersectsOrientedBox(&R3D.viewState.frustum, *box)) continue;

        cluster_item_t item = {
            .index      = i,
            .center     = to_view(box->center),
            .shape      = BOX,
            .boxAxes    = {to_view_direction(box->axisX), to_view_direction(box->axisY), to_view_direction(box->axisZ)},
            .boxExtents = {box->halfExtents.x, box->halfExtents.y, box->halfExtents.z},
        };

        for (int j = 0; j < 3; j++)
        {
            item.extent.x += fabsf(item.boxAxes[j].x) * item.boxExtents[j];
            item.extent.y += fabsf(item.boxAxes[j].y) * item.boxExtents[j];
            item.extent.z += fabsf(item.boxAxes[j].z) * item.boxExtents[j];
        }

        if (!set_item_range(&item, Vector3Length(box->halfExtents), item.extent.z)) continue;

        R3D_ARRAY_PUSH(G.items, item);
    }
}

/* Fits the depth slices to the depth range of the gathered items */
static r3d_cluster_slices_t fit_slices(bool ortho)
{
    r3d_cluster_slices_t slices = {.log = !ortho};
    float zMin = FLT_MAX, zMax = 0.0f;

    R3D_ARRAY_FOR_EACH(G.items, cluster_item_t, item)
    {
        zMin = R3D_MIN(zMin, item->z0);
        zMax = R3D_MAX(zMax, item->z1);
    }

    if (ortho)
    {
        slices.scale = R3D_CLUSTER_Z / R3D_MAX(zMax - zMin, 1e-4f);
        slices.bias = -zMin * slices.scale;
    }
    else
    {
        slices.scale = R3D_CLUSTER_Z / R3D_MAX(logf(zMax / zMin), 1e-4f);
        slices.bias = -logf(zMin) * slices.scale;
    }

    return slices;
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

static void setup_bounds(const r3d_cluster_slices_t* slices, bool ortho)
{
    const Matrix* proj = &R3D.viewState.proj;
    cluster_bounds_t* b = &G.bounds;

    for (int z = 0; z < R3D_CLUSTER_Z; z++)
    {
        float f0 = (z - slices->bias) / slices->scale;
        float f1 = (z + 1 - slices->bias) / slices->scale;
        b->z0[z] = slices->log ? expf(f0) : f0;
        b->z1[z] = slices->log ? expf(f1) : f1;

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

        float hz = 0.5f * (b->z1[z] - b->z0[z]);

        for (int y = 0; y < R3D_CLUSTER_Y; y++)
        {
            float hy = 0.5f * (b->y1[z][y] - b->y0[z][y]);
            for (int x = 0; x < R3D_CLUSTER_X; x++)
            {
                float hx = 0.5f * (b->x1[z][x] - b->x0[z][x]);
                b->radius[z][y][x] = sqrtf(hx * hx + hy * hy + hz * hz);
            }
        }
    }
}

/* Squared distance from the range [v - extent, v + extent] to the range [lo, hi] */
static inline float range_dist2(float v, float extent, float lo, float hi)
{
    float d = R3D_MAX(R3D_MAX(lo - v, v - hi) - extent, 0.0f);
    return d * d;
}

/*
 * Cone vs sphere test from Bart Wronski "Cull that cone!" without square root
 * the distance from the center to the cone side 'cos * perp - v1 * sin' is compared squared
 */
static bool cone_intersects_sphere(const cluster_item_t* item, Vector3 center, float radius)
{
    Vector3 v = Vector3Subtract(center, item->apex);
    float v1 = Vector3DotProduct(v, item->axis);
    if (v1 < -radius || v1 > item->range + radius) return false;

    float rhs = radius + v1 * item->sinAngle;
    if (rhs < 0.0f) return false;

    float perp2 = r3d_vector3_len_sq(v) - v1 * v1;
    return item->cosAngle2 * perp2 <= rhs * rhs;
}

static bool cone_intersects_cell(const cluster_item_t* item, int z, int y, int x)
{
    const cluster_bounds_t* b = &G.bounds;

    Vector3 center = {
        0.5f * (b->x0[z][x] + b->x1[z][x]),
        0.5f * (b->y0[z][y] + b->y1[z][y]),
        0.5f * (b->z0[z] + b->z1[z]),
    };

    return cone_intersects_sphere(item, center, b->radius[z][y][x]);
}

/* Bounding sphere of the cells of a row from 'x0' to 'x1' */
static bool cone_intersects_row(const cluster_item_t* item, int z, int y, int x0, int x1)
{
    const cluster_bounds_t* b = &G.bounds;

    float hx = 0.5f * (b->x1[z][x1] - b->x0[z][x0]);
    float hy = 0.5f * (b->y1[z][y] - b->y0[z][y]);
    float hz = 0.5f * (b->z1[z] - b->z0[z]);

    Vector3 center = {b->x0[z][x0] + hx, b->y0[z][y] + hy, b->z0[z] + hz};

    return cone_intersects_sphere(item, center, sqrtf(hx * hx + hy * hy + hz * hz));
}

/* Box vs bounding sphere of the cell */
static bool box_intersects_cell(const cluster_item_t* item, int z, int y, int x)
{
    const cluster_bounds_t* b = &G.bounds;

    Vector3 d = {
        0.5f * (b->x0[z][x] + b->x1[z][x]) - item->center.x,
        0.5f * (b->y0[z][y] + b->y1[z][y]) - item->center.y,
        0.5f * (b->z0[z] + b->z1[z]) - item->center.z,
    };

    float dist2 = 0.0f;
    for (int i = 0; i < 3; i++)
    {
        float outside = R3D_MAX(fabsf(Vector3DotProduct(d, item->boxAxes[i])) - item->boxExtents[i], 0.0f);
        dist2 += outside * outside;
    }

    return dist2 <= b->radius[z][y][x] * b->radius[z][y][x];
}

static void push_pair(uint32_t entry, int index)
{
    G.pairs.data[G.pairs.count++] = (entry << 16) | (uint32_t)index;
}

/* Collects the (cluster, index) pairs in order, the distance test is done axis by axis */
static void collect_pairs(const r3d_cluster_slices_t* slices, bool columns)
{
    const cluster_bounds_t* b = &G.bounds;
    G.pairs.count = 0;

    R3D_ARRAY_FOR_EACH(G.items, cluster_item_t, item)
    {
        int s0 = depth_to_slice(slices, item->z0);
        int s1 = depth_to_slice(slices, item->z1);
        size_t tiles = (size_t)(item->y1 - item->y0 + 1) * (item->x1 - item->x0 + 1);
        size_t cells = (size_t)(s1 - s0 + 2) * tiles;

        if (G.indices.count + G.pairs.count + cells > (size_t)G.maxTexels) break;
        R3D_ARRAY_RESERVE(G.pairs, cells);

        if (columns)
        {
            for (int y = item->y0; y <= item->y1; y++)
            {
                for (int x = item->x0; x <= item->x1; x++)
                {
                    push_pair((uint32_t)(R3D_CLUSTER_COUNT + x + R3D_CLUSTER_X * y), item->index);
                }
            }
        }

        Vector3 c = item->center;
        Vector3 e = item->extent;
        float r2 = item->radius * item->radius;

        for (int z = s0; z <= s1; z++)
        {
            float dz2 = range_dist2(c.z, e.z, b->z0[z], b->z1[z]);
            if (dz2 > r2) continue;

            for (int y = item->y0; y <= item->y1; y++)
            {
                float dzy2 = dz2 + range_dist2(c.y, e.y, b->y0[z][y], b->y1[z][y]);
                if (dzy2 > r2) continue;

                if (item->shape == CONE && item->x0 != item->x1 && !cone_intersects_row(item, z, y, item->x0, item->x1)) continue;

                uint32_t row = (uint32_t)(R3D_CLUSTER_X * (y + R3D_CLUSTER_Y * z));

                for (int x = item->x0; x <= item->x1; x++)
                {
                    if (dzy2 + range_dist2(c.x, e.x, b->x0[z][x], b->x1[z][x]) > r2) continue;
                    if (item->shape == CONE && !cone_intersects_cell(item, z, y, x)) continue;
                    if (item->shape == BOX && !box_intersects_cell(item, z, y, x)) continue;
                    push_pair(row + x, item->index);
                }
            }
        }
    }
}

/* Counting sort of the pairs into the lists of a table, stable so each list keeps the order of the items */
static void fill_clusters(uint32_t* table, uint32_t firstShadowed)
{
    memset(G.counts, 0, sizeof(G.counts));
    memset(G.shadowed, 0, sizeof(G.shadowed));

    for (size_t i = 0; i < G.pairs.count; i++)
    {
        uint32_t entry = G.pairs.data[i] >> 16;
        G.counts[entry]++;
        G.shadowed[entry] += (G.pairs.data[i] & 0xFFFF) >= firstShadowed;
    }

    uint32_t offset = (uint32_t)G.indices.count;
    for (int i = 0; i < TABLE_SIZE; i++)
    {
        uint32_t count = G.counts[i];
        table[2 * i + 0] = offset;
        table[2 * i + 1] = (count - G.shadowed[i]) | (G.shadowed[i] << 16);
        G.counts[i] = offset; // Becomes the write cursor
        offset += count;
    }

    R3D_ARRAY_RESERVE(G.indices, G.pairs.count);
    G.indices.count = offset;

    for (size_t i = 0; i < G.pairs.count; i++)
    {
        uint32_t pair = G.pairs.data[i];
        G.indices.data[G.counts[pair >> 16]++] = (uint16_t)(pair & 0xFFFF);
    }
}

/* Builds a grid with the gathered items */
static void build_grid(r3d_cluster_grid_t grid, uint32_t firstShadowed)
{
    uint32_t* table = &G.table[2 * r3d_cluster_table_offset(grid)];
    bool ortho = (R3D.viewState.camera.projection == R3D_PROJECTION_ORTHOGRAPHIC);

    G.grids[grid].active = (G.items.count > 0);

    if (!G.grids[grid].active)
    {
        // Not read for the probes, whose shaders use an empty list instead
        if (grid == R3D_CLUSTER_GRID_LIGHT) memset(table, 0, TABLE_SIZE * 2 * sizeof(uint32_t));
        G.grids[grid].slices = (r3d_cluster_slices_t) {.scale = 0.0f, .bias = -1.0f};
        return;
    }

    r3d_cluster_slices_t slices = fit_slices(ortho);
    G.grids[grid].slices = slices;

    setup_bounds(&slices, ortho);
    collect_pairs(&slices, grid == R3D_CLUSTER_GRID_LIGHT);
    fill_clusters(table, firstShadowed);
}

/* Starts a flat list which can receive 'capacity' indices */
static r3d_cluster_list_t begin_list(int capacity)
{
    R3D_ARRAY_RESERVE(G.indices, capacity);
    return (r3d_cluster_list_t) {.offset = (int)G.indices.count};
}

static int end_list(r3d_cluster_list_t list)
{
    R3D_ARRAY_PUSH(G.lists, list);
    return (int)G.lists.count - 1;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_cluster_init(void)
{
    memset(&G, 0, sizeof(G));

    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &G.maxTexels);

    r3d_gl_stream_texture_create(&G.dataTex, GL_RGBA32F);
    r3d_gl_stream_texture_create(&G.tableTex, GL_RG32UI);
    r3d_gl_stream_texture_create(&G.indexTex, GL_R16UI);

    return true;
}

void r3d_cluster_quit(void)
{
    R3D_ARRAY_FREE(G.items);
    R3D_ARRAY_FREE(G.lists);
    R3D_ARRAY_FREE(G.pairs);
    R3D_ARRAY_FREE(G.indices);
    R3D_ARRAY_FREE(G.data);

    r3d_gl_stream_texture_destroy(&G.dataTex);
    r3d_gl_stream_texture_destroy(&G.tableTex);
    r3d_gl_stream_texture_destroy(&G.indexTex);
}

float* r3d_cluster_data(int texel, int count)
{
    size_t length = (size_t)(texel + count) * 4;
    if (G.data.count < length) R3D_ARRAY_RESIZE(G.data, length);
    return &G.data.data[texel * 4];
}

int r3d_cluster_data_size(void)
{
    return (int)(G.data.count / 4);
}

int r3d_cluster_data_max_size(void)
{
    return G.maxTexels;
}

void r3d_cluster_data_clear(void)
{
    G.data.count = 0;
}

void r3d_cluster_data_upload(void)
{
    r3d_gl_stream_texture_upload(&G.dataTex, G.data.data, G.data.count * sizeof(float));
}

void r3d_cluster_build(void)
{
    r3d_cluster_clear_lists();

    const r3d_light_counts_t* counts = r3d_light_counts();

    gather_lights();
    build_grid(R3D_CLUSTER_GRID_LIGHT, (uint32_t)(counts->dir + counts->local - counts->localShadowed));

    gather_probes();
    build_grid(R3D_CLUSTER_GRID_PROBE, UINT32_MAX);

    G.built = true;
}

void r3d_cluster_clear_lists(void)
{
    G.indices.count = 0;
    G.lists.count = 0;
    G.built = false;
}

int r3d_cluster_add_light_list(const R3D_Frustum* frustum)
{
    const r3d_light_counts_t* counts = r3d_light_counts();
    int end = R3D_MIN(counts->dir + counts->local, UINT16_MAX + 1);

    r3d_cluster_list_t list = begin_list(end - counts->dir);

    for (int i = counts->dir; i < end; i++)
    {
        if (G.indices.count >= (size_t)G.maxTexels) break;

        const r3d_light_data_t* light = r3d_light_get(i);
        if (!R3D_FrustumIntersectsSphere(frustum, light->volume.center, light->volume.radius)) continue;

        G.indices.data[G.indices.count++] = (uint16_t)i;

        if (light_is_shadowed(i)) list.shadowed++;
        else list.count++;
    }

    return end_list(list);
}

int r3d_cluster_add_probe_list(const R3D_Frustum* frustum, uint32_t excluded)
{
    int count = 0;
    const r3d_probe_entry_t* entries = r3d_probe_entries(&count);

    r3d_cluster_list_t list = begin_list(count);

    for (int i = 0; i < count; i++)
    {
        if (G.indices.count >= (size_t)G.maxTexels) break;

        if (entries[i].handle == excluded || !r3d_probe_is_captured(entries[i].handle)) continue;
        if (!R3D_FrustumIntersectsOrientedBox(frustum, entries[i].influence)) continue;

        G.indices.data[G.indices.count++] = (uint16_t)i;
        list.count++;
    }

    return end_list(list);
}

r3d_cluster_list_t r3d_cluster_get_list(int id, bool shadows)
{
    r3d_cluster_list_t list = G.lists.data[id];
    if (!shadows)
    {
        list.count += list.shadowed;
        list.shadowed = 0;
    }
    return list;
}

void r3d_cluster_upload(void)
{
    if (G.built)
    {
        // The grid of the probes comes last, it is left out when empty
        int grids = G.grids[R3D_CLUSTER_GRID_PROBE].active ? 2 : 1;
        r3d_gl_stream_texture_upload(&G.tableTex, G.table, grids * TABLE_SIZE * 2 * sizeof(uint32_t));
    }

    r3d_gl_stream_texture_upload(&G.indexTex, G.indices.data, G.indices.count * sizeof(uint16_t));
}

bool r3d_cluster_is_active(r3d_cluster_grid_t grid)
{
    return G.grids[grid].active;
}

r3d_cluster_slices_t r3d_cluster_slices(r3d_cluster_grid_t grid)
{
    return G.grids[grid].slices;
}

int r3d_cluster_table_offset(r3d_cluster_grid_t grid)
{
    return (int)grid * TABLE_SIZE;
}

GLuint r3d_cluster_data_texture(void)
{
    return G.dataTex.texture;
}

GLuint r3d_cluster_table_texture(void)
{
    return G.tableTex.texture;
}

GLuint r3d_cluster_index_texture(void)
{
    return G.indexTex.texture;
}
