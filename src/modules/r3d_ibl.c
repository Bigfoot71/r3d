/* r3d_ibl.c -- Internal R3D image based lighting module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_ibl.h"

#include <r3d_config.h>
#include <string.h>

#include "../common/r3d_helper.h"
#include "../common/r3d_array.h"
#include "../r3d_core_state.h"
#include "./r3d_framebuffer.h"

// ========================================
// CONSTANTS
// ========================================

#define LAYER_GROWTH    8
#define MAX_LAYERS      (256 / 6)   //< Minimum of GL_MAX_ARRAY_TEXTURE_LAYERS in OpenGL 3.3, a cubemap takes 6
#define CUBEMAP_FORMAT  GL_RGBA16F

// ========================================
// MODULE STATE
// ========================================

typedef struct {
    GLuint texture;             //< GL_TEXTURE_CUBE_MAP_ARRAY, 0 until a layer is needed
    int size;
    int levels;
    R3D_ARRAY(bool) layers;     //< True if the layer is in use
} ibl_array_t;

typedef struct {
    GLuint texture;
    bool used;
} ibl_capture_t;

static struct {
    ibl_array_t maps[R3D_IBL_MAP_COUNT];
    R3D_ARRAY(ibl_capture_t) captures;
    GLuint captureDepth;        //< Shared by all the captures, 0 until one is needed
} G;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static void set_cubemap_parameters(GLenum target, int levels)
{
    glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(target, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, (levels > 1) ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, levels - 1);
}

static GLuint create_array_texture(int size, int levels, int layers)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, texture);

    for (int level = 0; level < levels; level++)
    {
        int levelSize = R3D_MAX(size >> level, 1);
        glTexImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, level, CUBEMAP_FORMAT, levelSize, levelSize, layers * 6, 0, GL_RGBA, GL_FLOAT, NULL);
    }

    set_cubemap_parameters(GL_TEXTURE_CUBE_MAP_ARRAY, levels);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, 0);

    return texture;
}

static GLuint create_capture_texture(int size)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, texture);

    int levels = r3d_get_mip_levels_1d(size);

    for (int level = 0; level < levels; level++)
    {
        int levelSize = R3D_MAX(size >> level, 1);
        for (int face = 0; face < 6; face++)
        {
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, level, CUBEMAP_FORMAT, levelSize, levelSize, 0, GL_RGBA, GL_FLOAT, NULL);
        }
    }

    set_cubemap_parameters(GL_TEXTURE_CUBE_MAP, levels);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

    return texture;
}

static GLuint create_capture_depth(int size)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, size, size, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);

    return texture;
}

static void destroy_texture(GLuint* texture)
{
    if (*texture == 0) return;
    r3d_framebuffer_forget_texture(*texture);
    glDeleteTextures(1, texture);
    *texture = 0;
}

static void bind_array_fbo(const ibl_array_t* array, int layer, int face, int level)
{
    int size = R3D_MAX(array->size >> level, 1);

    r3d_framebuffer_bind(&(r3d_framebuffer_t) {
        .color = {{.texture = array->texture, .target = GL_TEXTURE_CUBE_MAP_ARRAY, .level = level, .layer = layer * 6 + face}},
        .width = size, .height = size,
        .uncached = true,
    });
}

/* Adds free layers to an array, its content is copied into a larger texture */
static void grow_array(ibl_array_t* array)
{
    int oldCount = (int)array->layers.count;
    int newCount = R3D_MIN(oldCount + LAYER_GROWTH, MAX_LAYERS);

    GLuint texture = create_array_texture(array->size, array->levels, newCount);

    if (oldCount > 0)
    {
        r3d_framebuffer_save_state();

        for (int level = 0; level < array->levels; level++)
        {
            int size = R3D_MAX(array->size >> level, 1);
            for (int i = 0; i < oldCount * 6; i++)
            {
                bind_array_fbo(array, i / 6, i % 6, level);
                glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, texture);
                glCopyTexSubImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, level, 0, 0, i, 0, 0, size, size);
            }
        }

        glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, 0);
        r3d_framebuffer_restore_state();
    }

    destroy_texture(&array->texture);
    array->texture = texture;

    R3D_ARRAY_RESIZE(array->layers, newCount);
}

/* Returns the index + 1 of the reserved layer, see R3D_AmbientMap, or 0 if the array is full */
static uint32_t acquire_layer(ibl_array_t* array)
{
    size_t layer = 0;
    while (layer < array->layers.count && array->layers.data[layer]) layer++;

    if (layer == MAX_LAYERS) return 0;
    if (layer == array->layers.count) grow_array(array);
    array->layers.data[layer] = true;

    return (uint32_t)layer + 1;
}

static void release_layer(ibl_array_t* array, uint32_t id)
{
    if (id > 0 && id <= array->layers.count) array->layers.data[id - 1] = false;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_ibl_init(void)
{
    memset(&G, 0, sizeof(G));

    G.maps[R3D_IBL_MAP_IRRADIANCE].size = R3D_HINT(R3D_HINT_IBL_IRRADIANCE_SIZE);
    G.maps[R3D_IBL_MAP_IRRADIANCE].levels = 1;

    G.maps[R3D_IBL_MAP_PREFILTER].size = R3D_HINT(R3D_HINT_IBL_PREFILTER_SIZE);
    G.maps[R3D_IBL_MAP_PREFILTER].levels = r3d_get_mip_levels_1d(R3D_HINT(R3D_HINT_IBL_PREFILTER_SIZE));

    return true;
}

void r3d_ibl_quit(void)
{
    for (int i = 0; i < R3D_IBL_MAP_COUNT; i++)
    {
        destroy_texture(&G.maps[i].texture);
        R3D_ARRAY_FREE(G.maps[i].layers);
    }

    for (size_t i = 0; i < G.captures.count; i++)
    {
        destroy_texture(&G.captures.data[i].texture);
    }

    R3D_ARRAY_FREE(G.captures);
    destroy_texture(&G.captureDepth);
}

R3D_AmbientMap r3d_ibl_acquire(R3D_AmbientFlags flags)
{
    R3D_AmbientMap map = {.flags = flags};

    bool irradiance = R3D_BIT_ANY(flags, R3D_AMBIENT_ILLUMINATION);
    bool prefilter = R3D_BIT_ANY(flags, R3D_AMBIENT_REFLECTION);

    if (irradiance) map.irradiance = acquire_layer(&G.maps[R3D_IBL_MAP_IRRADIANCE]);
    if (prefilter) map.prefilter = acquire_layer(&G.maps[R3D_IBL_MAP_PREFILTER]);

    if ((irradiance && map.irradiance == 0) || (prefilter && map.prefilter == 0))
    {
        R3D_TRACELOG(LOG_WARNING, "No more room for ambient maps and probes (max: %d per component)", MAX_LAYERS);
        r3d_ibl_release(map);
        return (R3D_AmbientMap) {0};
    }

    return map;
}

void r3d_ibl_release(R3D_AmbientMap map)
{
    release_layer(&G.maps[R3D_IBL_MAP_IRRADIANCE], map.irradiance);
    release_layer(&G.maps[R3D_IBL_MAP_PREFILTER], map.prefilter);
}

void r3d_ibl_bind_fbo(r3d_ibl_map_t map, int layer, int face, int level)
{
    R3D_ASSERT(level < G.maps[map].levels);
    bind_array_fbo(&G.maps[map], layer, face, level);
}

GLuint r3d_ibl_texture(r3d_ibl_map_t map)
{
    return G.maps[map].texture;
}

int r3d_ibl_levels(r3d_ibl_map_t map)
{
    return G.maps[map].levels;
}

int r3d_ibl_capture_acquire(void)
{
    size_t capture = 0;
    while (capture < G.captures.count && G.captures.data[capture].used) capture++;

    if (capture == G.captures.count)
    {
        ibl_capture_t created = {.texture = create_capture_texture(r3d_ibl_capture_size())};
        R3D_ARRAY_PUSH(G.captures, created);
    }

    if (G.captureDepth == 0) G.captureDepth = create_capture_depth(r3d_ibl_capture_size());

    G.captures.data[capture].used = true;

    return (int)capture;
}

void r3d_ibl_capture_release(int capture)
{
    G.captures.data[capture].used = false;
}

void r3d_ibl_capture_bind_fbo(int capture, int face)
{
    r3d_framebuffer_bind(&(r3d_framebuffer_t) {
        .color = {{
            .texture = G.captures.data[capture].texture,
            .target = GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
            .load = R3D_LOAD_OP_CLEAR, .clear = {0.0f, 0.0f, 0.0f, 1.0f},
        }},
        .depth = {.texture = G.captureDepth, .load = R3D_LOAD_OP_CLEAR, .clear = {1.0f, 0.0f}},
        .stencilLoad = R3D_LOAD_OP_CLEAR,
        .width = r3d_ibl_capture_size(), .height = r3d_ibl_capture_size(),
    });
}

GLuint r3d_ibl_capture_resolve(int capture)
{
    GLuint texture = G.captures.data[capture].texture;

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, texture);
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

    return texture;
}

int r3d_ibl_capture_size(void)
{
    // The sharpest reflections are a copy of the capture
    return R3D_HINT(R3D_HINT_IBL_PREFILTER_SIZE);
}
