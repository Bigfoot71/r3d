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

#define MAP_FORMAT              GL_RGBA16F

#define MAX_IRRADIANCES         1024        //< GL_MAX_TEXTURE_SIZE, the texture takes 56 KiB
#define MAX_PREFILTERS          (256 / 6)   //< GL_MAX_ARRAY_TEXTURE_LAYERS, a cubemap takes 6

#define IRRADIANCE_TEXELS       7           //< L2 spherical harmonics, 9 RGB coefficients
#define PREFILTER_GROWTH        8

// ========================================
// MODULE STATE
// ========================================

typedef struct {
    GLuint texture;
    bool used;
} ibl_capture_t;

static struct {
    struct {
        GLuint texture;         //< GL_TEXTURE_2D with a row per irradiance, 0 until one is needed
        bool used[MAX_IRRADIANCES];
    } irradiance;
    struct {
        GLuint texture;         //< GL_TEXTURE_CUBE_MAP_ARRAY, 0 until a layer is needed
        int size;
        int levels;
        bool used[MAX_PREFILTERS];
        int count;              //< Allocated layers
    } prefilter;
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

static GLuint create_irradiance_texture(void)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, MAP_FORMAT, IRRADIANCE_TEXELS, MAX_IRRADIANCES, 0, GL_RGBA, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);

    return texture;
}

static GLuint create_prefilter_texture(int size, int levels, int layers)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, texture);

    for (int level = 0; level < levels; level++)
    {
        int levelSize = R3D_MAX(size >> level, 1);
        glTexImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, level, MAP_FORMAT, levelSize, levelSize, layers * 6, 0, GL_RGBA, GL_FLOAT, NULL);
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
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, level, MAP_FORMAT, levelSize, levelSize, 0, GL_RGBA, GL_FLOAT, NULL);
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

/* Adds free layers to the prefiltered maps, their content is copied into a larger texture */
static void grow_prefilter(void)
{
    int oldCount = G.prefilter.count;
    int newCount = R3D_MIN(oldCount + PREFILTER_GROWTH, MAX_PREFILTERS);

    GLuint texture = create_prefilter_texture(G.prefilter.size, G.prefilter.levels, newCount);

    if (oldCount > 0)
    {
        r3d_framebuffer_save_state();

        for (int level = 0; level < G.prefilter.levels; level++)
        {
            int size = R3D_MAX(G.prefilter.size >> level, 1);
            for (int i = 0; i < oldCount * 6; i++)
            {
                r3d_ibl_bind_prefilter(i / 6, i % 6, level);
                glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, texture);
                glCopyTexSubImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, level, 0, 0, i, 0, 0, size, size);
            }
        }

        glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, 0);
        r3d_framebuffer_restore_state();
    }

    destroy_texture(&G.prefilter.texture);
    G.prefilter.texture = texture;
    G.prefilter.count = newCount;
}

/* Returns the index + 1 of the reserved slot, see R3D_AmbientMap, or 0 if they are all in use */
static uint32_t acquire_slot(bool* used, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (used[i]) continue;
        used[i] = true;
        return (uint32_t)i + 1;
    }
    return 0;
}

static void release_slot(bool* used, int count, uint32_t id)
{
    if (id > 0 && id <= (uint32_t)count) used[id - 1] = false;
}

static uint32_t acquire_irradiance(void)
{
    uint32_t id = acquire_slot(G.irradiance.used, MAX_IRRADIANCES);

    if (id == 0) R3D_TRACELOG(LOG_WARNING, "No more room for the illumination of probes and ambient maps (max: %d)", MAX_IRRADIANCES);
    else if (G.irradiance.texture == 0) G.irradiance.texture = create_irradiance_texture();

    return id;
}

static uint32_t acquire_prefilter(void)
{
    uint32_t id = acquire_slot(G.prefilter.used, MAX_PREFILTERS);

    if (id == 0) R3D_TRACELOG(LOG_WARNING, "No more room for the reflections of probes and ambient maps (max: %d)", MAX_PREFILTERS);
    else if ((int)id > G.prefilter.count) grow_prefilter();

    return id;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_ibl_init(void)
{
    memset(&G, 0, sizeof(G));

    G.prefilter.size = R3D_HINT(R3D_HINT_IBL_PREFILTER_SIZE);
    G.prefilter.levels = r3d_get_mip_levels_1d(G.prefilter.size);

    return true;
}

void r3d_ibl_quit(void)
{
    destroy_texture(&G.irradiance.texture);
    destroy_texture(&G.prefilter.texture);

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

    if (irradiance) map.irradiance = acquire_irradiance();
    if (prefilter) map.prefilter = acquire_prefilter();

    if ((irradiance && map.irradiance == 0) || (prefilter && map.prefilter == 0))
    {
        r3d_ibl_release(map);
        return (R3D_AmbientMap) {0};
    }

    return map;
}

void r3d_ibl_release(R3D_AmbientMap map)
{
    release_slot(G.irradiance.used, MAX_IRRADIANCES, map.irradiance);
    release_slot(G.prefilter.used, MAX_PREFILTERS, map.prefilter);
}

void r3d_ibl_bind_irradiance(int row)
{
    r3d_framebuffer_bind(&(r3d_framebuffer_t) {
        .color = {{.texture = G.irradiance.texture}},
        .width = IRRADIANCE_TEXELS, .height = MAX_IRRADIANCES,
    });
    glViewport(0, row, IRRADIANCE_TEXELS, 1);
}

void r3d_ibl_bind_prefilter(int layer, int face, int level)
{
    R3D_ASSERT(level < G.prefilter.levels);

    int size = R3D_MAX(G.prefilter.size >> level, 1);

    r3d_framebuffer_bind(&(r3d_framebuffer_t) {
        .color = {{.texture = G.prefilter.texture, .target = GL_TEXTURE_CUBE_MAP_ARRAY, .level = level, .layer = layer * 6 + face}},
        .width = size, .height = size,
        .uncached = true,
    });
}

GLuint r3d_ibl_irradiance_texture(void)
{
    return G.irradiance.texture;
}

GLuint r3d_ibl_prefilter_texture(void)
{
    return G.prefilter.texture;
}

int r3d_ibl_prefilter_levels(void)
{
    return G.prefilter.levels;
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
