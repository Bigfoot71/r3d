/* r3d_shadow.c -- Internal R3D shadow module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_shadow.h"

#include <r3d_config.h>
#include <raymath.h>
#include <string.h>
#include <float.h>
#include <math.h>

#include "../common/r3d_helper.h"
#include "../common/r3d_array.h"
#include "../common/r3d_math.h"
#include "../r3d_core_state.h"
#include "./r3d_framebuffer.h"
#include "./r3d_probe.h"

// ========================================
// CONSTANTS
// ========================================

#define MAX_PAGES       256     //< Minimum of GL_MAX_ARRAY_TEXTURE_LAYERS in OpenGL 3.3
#define MIN_TILE_SIZE   16
#define MAX_LEVELS      16      //< Halvings of a page, more than enough

#define SOFTNESS_BIAS   4.0f    //< Slope bias per unit of softness, the filter reads below the inclined surfaces

/*
 * Near plane over the range, far enough to keep the 16 bits depth precise (spot/omni).
 * The casters before it are clamped on it, those touching the light are clipped in scene.vert.
 */
#define NEAR_RATIO      0.02f

#define OMNI_GUARD      1.0625f //< Widens the omni faces so that the filter stays in their tile, see SHADOW_OMNI_RADIUS

// ========================================
// MODULE STATE
// ========================================

typedef struct {
    int page;
    int x, y;
} tile_t;

typedef R3D_ARRAY(tile_t) tile_array_t;

/* State of a shadow map kept between frames, at the index 'handle - 1' */
typedef struct {
    R3D_LightType type;
    int size;
    tile_t tiles[6];
    R3D_Light source;           //< Light at the last update
    Matrix viewProj;            //< Projection of the tile (dir/spot)
    float extent;               //< Half width of the projection (dir), or at one unit from the light (spot/omni)
    uint8_t pending;            //< Tiles to render, one bit each
    bool updated;               //< Updated at least once
    bool used;
} shadow_state_t;

/* Shadow map pushed with a light */
typedef struct {
    R3D_ShadowMap map;
} shadow_entry_t;

/* Volume seen by a camera or a tile */
typedef struct {
    R3D_Frustum frustum;
    Vector3 corners[8];
} shadow_volume_t;

static struct {
    R3D_ARRAY(shadow_state_t) states;
    R3D_ARRAY(shadow_entry_t) entries;
    R3D_ARRAY(r3d_shadow_job_t) jobs;
    R3D_ARRAY(shadow_volume_t) views;   //< What must be lit in this frame
    tile_array_t freeTiles[MAX_LEVELS]; //< Free tiles of size 'pageSize >> level'
    GLuint texture;                     //< GL_TEXTURE_2D_ARRAY, 0 until a page is needed
    int pageCount;
    int pageSize;
} G;

// ========================================
// ATLAS FUNCTIONS
// ========================================

static GLuint create_atlas_texture(int pageCount)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);

    const GLenum target = GL_TEXTURE_2D_ARRAY;

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(target, texture);
    glTexImage3D(target, 0, GL_DEPTH_COMPONENT16, G.pageSize, G.pageSize, pageCount, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, NULL);
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(target, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(target, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glBindTexture(target, 0);

    return texture;
}

static void destroy_atlas_texture(void)
{
    if (G.texture == 0) return;
    r3d_framebuffer_forget_texture(G.texture);
    glDeleteTextures(1, &G.texture);
    G.texture = 0;
}

/* Adds a page to the atlas, its content is copied into a larger texture */
static bool add_page(void)
{
    if (G.pageCount == MAX_PAGES) return false;

    tile_t page = {.page = G.pageCount};
    GLuint texture = create_atlas_texture(G.pageCount + 1);

    // Before the copies, rendering to the texture after them can make the driver move its content through the CPU
    r3d_framebuffer_save_state();
    r3d_framebuffer_bind(&(r3d_framebuffer_t) {
        .depth = {.texture = texture, .target = GL_TEXTURE_2D_ARRAY, .layer = page.page, .load = R3D_LOAD_OP_CLEAR, .clear = {1.0f}},
        .width = G.pageSize, .height = G.pageSize, .uncached = true,
    });
    r3d_framebuffer_restore_state();

    if (G.pageCount > 0)
    {
        r3d_framebuffer_copy_layers(&(r3d_framebuffer_copy_t) {
            .src = G.texture, .dst = texture, .target = GL_TEXTURE_2D_ARRAY,
            .size = G.pageSize, .levels = 1, .layers = G.pageCount,
            .depth = true,
        });
    }

    destroy_atlas_texture();
    G.texture = texture;
    G.pageCount++;
    R3D_ARRAY_PUSH(G.freeTiles[0], page);

    return true;
}

static bool acquire_tile(int level, tile_t* tile)
{
    tile_array_t* freeTiles = &G.freeTiles[level];

    if (freeTiles->count == 0)
    {
        if (level == 0)
        {
            if (!add_page()) return false;
        }
        else
        {
            // Splits a larger tile in four
            tile_t parent;
            if (!acquire_tile(level - 1, &parent)) return false;

            int size = G.pageSize >> level;
            for (int i = 3; i >= 0; i--)
            {
                tile_t child = {parent.page, parent.x + (i & 1) * size, parent.y + (i >> 1) * size};
                R3D_ARRAY_PUSH(*freeTiles, child);
            }
        }
    }

    *tile = R3D_ARRAY_POP(*freeTiles);
    return true;
}

static void release_tile(int level, tile_t tile)
{
    tile_array_t* freeTiles = &G.freeTiles[level];

    if (level > 0)
    {
        int parentSize = G.pageSize >> (level - 1);
        tile_t parent = {tile.page, tile.x & ~(parentSize - 1), tile.y & ~(parentSize - 1)};

        size_t siblings[4], count = 0;
        for (size_t i = 0; i < freeTiles->count; i++)
        {
            const tile_t* t = &freeTiles->data[i];
            bool sibling = (t->page == parent.page)
                && (t->x & ~(parentSize - 1)) == parent.x
                && (t->y & ~(parentSize - 1)) == parent.y;
            if (sibling) siblings[count++] = i;
        }

        // The four parts are free, merges them
        if (count == 3)
        {
            while (count > 0) freeTiles->data[siblings[--count]] = R3D_ARRAY_POP(*freeTiles);
            release_tile(level - 1, parent);
            return;
        }
    }

    R3D_ARRAY_PUSH(*freeTiles, tile);
}

static int tile_level(int size)
{
    int level = 0;
    while ((G.pageSize >> level) > size) level++;
    return level;
}

static int tile_count(R3D_LightType type)
{
    return (type == R3D_LIGHT_OMNI) ? 6 : 1;
}

// ========================================
// PROJECTION FUNCTIONS
// ========================================

static shadow_state_t* get_state(uint32_t handle)
{
    return &G.states.data[handle - 1];
}

/* Bounding sphere of what the camera sees within a distance, returns its radius */
static float camera_bounding_sphere(const r3d_core_view_t* view, float range, Vector3* center)
{
    const R3D_Camera* camera = &view->camera;
    float aspect = (float)view->aspect;

    float halfHeight = (camera->projection == R3D_PROJECTION_ORTHOGRAPHIC)
        ? (float)camera->fovy * 0.5f
        : range * tanf((float)camera->fovy * (DEG2RAD * 0.5f));

    float halfDepth = range * 0.5f;
    *center = Vector3Add(camera->position, Vector3Scale(R3D_GetCameraForward(*camera), halfDepth));

    return sqrtf(halfHeight * halfHeight * (1.0f + aspect * aspect) + halfDepth * halfDepth);
}

/* Fits the projection of a directional light to a sphere, snapped to the texels so that it doesn't flicker */
static void fit_dir_projection(shadow_state_t* state, Vector3 center, float radius)
{
    Vector3 dir = Vector3Normalize(state->source.direction);

    float ax = fabsf(dir.x);
    float ay = fabsf(dir.y);
    float az = fabsf(dir.z);

    Vector3 axis  = (ax <= ay && ax <= az) ? (Vector3) {1,0,0} : (ay <= az) ? (Vector3) {0,1,0} : (Vector3) {0,0,1};
    Vector3 right = Vector3Normalize(Vector3CrossProduct(axis, dir));
    Vector3 up    = Vector3CrossProduct(dir, right);

    float texel = (radius * 2.0f) / (float)state->size;
    float cx = floorf(Vector3DotProduct(center, right) / texel) * texel;
    float cy = floorf(Vector3DotProduct(center, up) / texel) * texel;
    float cz = Vector3DotProduct(center, dir);

    Vector3 snapped = Vector3Add(Vector3Add(Vector3Scale(right, cx), Vector3Scale(up, cy)), Vector3Scale(dir, cz));
    Vector3 eye = Vector3Subtract(snapped, Vector3Scale(dir, radius));

    // The casters before the near plane are clamped on it
    Matrix view = MatrixLookAt(eye, snapped, up);
    Matrix proj = MatrixOrtho(-radius, radius, -radius, radius, 0.0, radius * 2.0f);

    state->viewProj = MatrixMultiply(view, proj);
    state->extent = radius;
}

static void set_spot_projection(shadow_state_t* state)
{
    const R3D_Light* light = &state->source;
    Vector3 dir = Vector3Normalize(light->direction);

    // Two texels around the cone for the filtering
    float halfAngle = Clamp(light->outerCutOff, 1.0f, 80.0f) * DEG2RAD;
    state->extent = tanf(halfAngle) / (1.0f - 4.0f / (float)state->size);

    Vector3 up = (fabsf(dir.y) > 0.99f) ? (Vector3) {1, 0, 0} : (Vector3) {0, 1, 0};
    Matrix view = MatrixLookAt(light->position, Vector3Add(light->position, dir), up);
    Matrix proj = MatrixPerspective(2.0f * atanf(state->extent), 1.0, light->range * NEAR_RATIO, light->range);

    state->viewProj = MatrixMultiply(view, proj);
}

static Matrix omni_view_proj(const R3D_Light* light, int face)
{
    Vector3 p = light->position;
    Matrix view = MatrixMultiply(MatrixTranslate(-p.x, -p.y, -p.z), R3D.matCubeViews[face]);
    Matrix proj = MatrixPerspective(2.0f * atanf(OMNI_GUARD), 1.0, light->range * NEAR_RATIO, light->range);
    return MatrixMultiply(view, proj);
}

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static void push_job(const shadow_entry_t* entry, int face, const Matrix* viewProj)
{
    r3d_shadow_job_t job = {
        .frustum  = R3D_ComputeFrustum(*viewProj),
        .viewProj = *viewProj,
        .cullMask = entry->map.cullMask,
        .handle   = entry->map.handle,
        .face     = face,
    };
    job.frustum.planes[R3D_PLANE_FRONT] = (Vector4) {0.0f, 0.0f, 0.0f, FLT_MAX};

    R3D_ARRAY_PUSH(G.jobs, job);
}

static shadow_volume_t make_volume(const Matrix* viewProj)
{
    shadow_volume_t volume = {.frustum = R3D_ComputeFrustum(*viewProj)};
    R3D_ComputeFrustumCorners(MatrixInvert(*viewProj), volume.corners);
    return volume;
}

/* What the camera and the captures of the frame can see, all must be lit */
static void gather_views(void)
{
    G.views.count = 0;

    if (R3D.viewport != NULL)
    {
        R3D_ARRAY_PUSH(G.views, make_volume(&R3D.viewState.viewProj));
    }

    int jobCount = 0;
    const r3d_probe_job_t* jobs = r3d_probe_jobs(&jobCount);

    for (int i = 0; i < jobCount; i++)
    {
        if (!jobs[i].shadows) continue;
        for (int face = jobs[i].firstFace; face < jobs[i].endFace; face++)
        {
            R3D_ARRAY_PUSH(G.views, make_volume(&jobs[i].views[face].viewProj));
        }
    }
}

static bool is_outside_a_plane(const shadow_volume_t* volume, const R3D_Frustum* frustum)
{
    for (int i = 0; i < R3D_PLANE_COUNT; i++)
    {
        Vector4 p = frustum->planes[i];

        int outside = 0;
        for (int j = 0; j < 8; j++)
        {
            Vector3 c = volume->corners[j];
            outside += (p.x * c.x + p.y * c.y + p.z * c.z + p.w < 0.0f);
        }
        if (outside == 8) return true;
    }
    return false;
}

static bool is_tile_visible(const Matrix* viewProj, Vector3 lightPosition)
{
    // From the light itself, not from the near plane
    shadow_volume_t tile = make_volume(viewProj);
    tile.frustum.planes[R3D_PLANE_FRONT] = (Vector4) {0.0f, 0.0f, 0.0f, FLT_MAX};
    for (int i = 0; i < 4; i++) tile.corners[i] = lightPosition;

    R3D_ARRAY_FOR_EACH(G.views, shadow_volume_t, view)
    {
        if (!is_outside_a_plane(&tile, &view->frustum) && !is_outside_a_plane(view, &tile.frustum)) return true;
    }
    return false;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_shadow_init(void)
{
    memset(&G, 0, sizeof(G));
    G.pageSize = R3D_HINT(R3D_HINT_SHADOW_PAGE_SIZE);
    return true;
}

void r3d_shadow_quit(void)
{
    destroy_atlas_texture();

    for (int i = 0; i < MAX_LEVELS; i++) R3D_ARRAY_FREE(G.freeTiles[i]);

    R3D_ARRAY_FREE(G.states);
    R3D_ARRAY_FREE(G.entries);
    R3D_ARRAY_FREE(G.jobs);
    R3D_ARRAY_FREE(G.views);
}

uint32_t r3d_shadow_load(R3D_LightType type, int* size)
{
    if (*size <= 0 || *size > G.pageSize)
    {
        R3D_TRACELOG(LOG_WARNING, "Invalid shadow map size: %d (max: %d, see R3D_HINT_SHADOW_PAGE_SIZE)", *size, G.pageSize);
        return 0;
    }

    int tileSize = R3D_MAX(r3d_next_power_of_two(*size), MIN_TILE_SIZE);
    *size = tileSize;

    shadow_state_t state = {.type = type, .size = tileSize, .used = true};

    int level = tile_level(tileSize);
    for (int i = 0; i < tile_count(type); i++)
    {
        if (acquire_tile(level, &state.tiles[i])) continue;

        R3D_TRACELOG(LOG_WARNING, "No more room for shadow maps (max: %d pages of %dx%d)", MAX_PAGES, G.pageSize, G.pageSize);
        while (i > 0) release_tile(level, state.tiles[--i]);
        return 0;
    }

    size_t index = 0;
    while (index < G.states.count && G.states.data[index].used) index++;
    if (index == G.states.count) R3D_ARRAY_RESIZE(G.states, index + 1);

    G.states.data[index] = state;
    return (uint32_t)index + 1;
}

void r3d_shadow_unload(uint32_t handle)
{
    shadow_state_t* state = get_state(handle);

    int level = tile_level(state->size);
    for (int i = 0; i < tile_count(state->type); i++)
    {
        release_tile(level, state->tiles[i]);
    }
    state->used = false;
}

bool r3d_shadow_is_valid(uint32_t handle, R3D_LightType type)
{
    if (handle == 0 || handle > G.states.count) return false;
    const shadow_state_t* state = get_state(handle);
    return state->used && state->type == type;
}

void r3d_shadow_clear(void)
{
    G.entries.count = 0;
    G.jobs.count = 0;
}

int r3d_shadow_push(const R3D_Light* light, const R3D_ShadowMap* map, bool update)
{
    shadow_state_t* state = get_state(map->handle);

    if (update || !state->updated)
    {
        state->source = *light;
        state->updated = true;
        state->pending = (uint8_t)((1 << tile_count(state->type)) - 1);

        switch (state->type)
        {
        case R3D_LIGHT_DIR:
            // Without camera it is done around each probe, see r3d_shadow_fit_dir()
            if (R3D.viewport != NULL)
            {
                Vector3 center;
                float radius = camera_bounding_sphere(&R3D.viewState, light->range, &center);
                fit_dir_projection(state, center, radius);
            }
            break;
        case R3D_LIGHT_SPOT:
            set_spot_projection(state);
            break;
        default:
            state->extent = OMNI_GUARD;
            break;
        }
    }

    if (map->opacity == 0.0f) return -1;

    shadow_entry_t entry = {.map = *map};
    R3D_ARRAY_PUSH(G.entries, entry);

    return (int)G.entries.count - 1;
}

void r3d_shadow_prepare(void)
{
    bool hasViews = false;

    R3D_ARRAY_FOR_EACH(G.entries, shadow_entry_t, entry)
    {
        shadow_state_t* state = get_state(entry->map.handle);
        if (state->pending == 0) continue;

        if (state->type == R3D_LIGHT_DIR)
        {
            if (R3D.viewport == NULL) continue;
            push_job(entry, 0, &state->viewProj);
            state->pending = 0;
            continue;
        }

        if (!hasViews) gather_views(), hasViews = true;

        for (int face = 0; face < tile_count(state->type); face++)
        {
            if (!(state->pending & (1 << face))) continue;

            Matrix viewProj = (state->type == R3D_LIGHT_OMNI) ? omni_view_proj(&state->source, face) : state->viewProj;
            if (!is_tile_visible(&viewProj, state->source.position)) continue;

            push_job(entry, face, &viewProj);
            state->pending &= (uint8_t)~(1 << face);
        }
    }
}

bool r3d_shadow_fit_dir(Vector3 center)
{
    G.jobs.count = 0;

    R3D_ARRAY_FOR_EACH(G.entries, shadow_entry_t, entry)
    {
        shadow_state_t* state = get_state(entry->map.handle);
        if (state->type != R3D_LIGHT_DIR) continue;

        fit_dir_projection(state, center, state->source.range);
        push_job(entry, 0, &state->viewProj);
        state->updated = false; //< The next frame must fit it to its camera
    }

    return G.jobs.count > 0;
}

int r3d_shadow_texel_count(int entry)
{
    return (get_state(G.entries.data[entry].map.handle)->type == R3D_LIGHT_OMNI) ? 8 : 7;
}

/*
 * Shadow texels, positions and sizes are in UV of the page:
 *   0: filter radius (at one unit from the light for spot/omni), opacity, depth bias, slope bias
 *   1: type, half size of the tile without its border, depth scale and offset (omni)
 * Then for each tile, one or six:
 *   center.xy, scale, page
 * Then the view projection rows (dir/spot only)
 */
void r3d_shadow_write_texels(int entry, float* texels)
{
    const R3D_ShadowMap* map = &G.entries.data[entry].map;
    const shadow_state_t* state = get_state(map->handle);

    bool dir = (state->type == R3D_LIGHT_DIR);
    bool omni = (state->type == R3D_LIGHT_OMNI);

    float halfSize = 0.5f * (float)state->size / (float)G.pageSize;
    float halfTexel = 0.5f / (float)G.pageSize;

    // From world units to the depth of the map for directional lights, spot/omni shaders move the point instead
    float biasScale = dir ? 0.5f / state->extent : 1.0f;

    // The filter also reads below the surfaces facing the light, when they are off the axis of the tile (spot/omni)
    float softness = R3D_MAX(map->softness, 0.0f);
    float depthBias = map->depthBias + (dir ? 0.0f : softness * R3D_MIN(state->extent, 1.0f));

    float* t = texels;
    *t++ = softness / state->extent * halfSize;
    *t++ = map->opacity;
    *t++ = depthBias * biasScale;
    *t++ = (map->slopeBias + softness * SOFTNESS_BIAS) * biasScale;

    // Depth of a perspective projection, as 'scale / z + offset'
    float near = state->source.range * NEAR_RATIO;
    float far = state->source.range;

    *t++ = (float)state->type;
    *t++ = halfSize - halfTexel;
    *t++ = omni ? -far * near / (far - near) : 0.0f;
    *t++ = omni ? far / (far - near) : 0.0f;

    for (int i = 0; i < tile_count(state->type); i++)
    {
        const tile_t* tile = &state->tiles[i];
        *t++ = (float)tile->x / (float)G.pageSize + halfSize;
        *t++ = (float)tile->y / (float)G.pageSize + halfSize;
        *t++ = omni ? halfSize / state->extent : halfSize;
        *t++ = (float)tile->page;
    }

    if (!omni)
    {
        const Matrix* m = &state->viewProj;
        const float rows[16] = {
            m->m0, m->m4, m->m8,  m->m12,
            m->m1, m->m5, m->m9,  m->m13,
            m->m2, m->m6, m->m10, m->m14,
            m->m3, m->m7, m->m11, m->m15,
        };
        memcpy(t, rows, sizeof(rows));
    }
}

const r3d_shadow_job_t* r3d_shadow_jobs(int* count)
{
    *count = (int)G.jobs.count;
    return G.jobs.data;
}

void r3d_shadow_bind(const r3d_shadow_job_t* job)
{
    const shadow_state_t* state = get_state(job->handle);
    const tile_t* tile = &state->tiles[job->face];

    r3d_framebuffer_bind(&(r3d_framebuffer_t) {
        .depth = {
            .texture = G.texture,
            .target = GL_TEXTURE_2D_ARRAY,
            .layer = tile->page,
            .load = R3D_LOAD_OP_CLEAR,
            .clear = {1.0f},
        },
        .x = tile->x, .y = tile->y,
        .width = state->size, .height = state->size,
        .clearArea = true,
    });
}

GLuint r3d_shadow_texture(void)
{
    return G.texture;
}
