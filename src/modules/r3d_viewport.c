/* r3d_viewport.c -- Internal R3D viewport module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_viewport.h"
#include <r3d_config.h>
#include <string.h>
#include <glad.h>

#include "../common/r3d_helper.h"
#include "../common/r3d_math.h"
#include "../r3d_core_state.h"
#include "./r3d_framebuffer.h"
#include "./r3d_shader.h"

// ========================================
// MODULE STATE
// ========================================

struct r3d_viewport R3D_MOD_VIEWPORT;

// ========================================
// TARGET DESCRIPTIONS
// ========================================

typedef struct {
    GLenum internalFormat, format, type;
    int div;                    //< 1 = full resolution, 2 = half resolution, 0 = 1x1
    bool chain;                 //< Full mip chain, single level otherwise
    GLenum minFilter, magFilter;
    float clear[4];
    bool whole;                 //< Always rendered over its whole size, not only the region
} target_desc_t;

#define FMT(i, f, t)    .internalFormat = (i), .format = (f), .type = (t)
#define RGBA8           FMT(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE)
#define RGB10A2         FMT(GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV)
#define RG8             FMT(GL_RG8, GL_RG, GL_UNSIGNED_BYTE)
#define R8              FMT(GL_R8, GL_RED, GL_UNSIGNED_BYTE)
#define RG16            FMT(GL_RG16, GL_RG, GL_UNSIGNED_SHORT)
#define R8UI            FMT(GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE)
#define R16F            FMT(GL_R16F, GL_RED, GL_HALF_FLOAT)
#define RG32F           FMT(GL_RG32F, GL_RG, GL_FLOAT)
#define RG16F           FMT(GL_RG16F, GL_RG, GL_HALF_FLOAT)
#define RGBA16F         FMT(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT)
#define R11G11B10F      FMT(GL_R11F_G11F_B10F, GL_RGB, GL_FLOAT)
#define D24S8           FMT(GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8)
#define D16             FMT(GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT)

#define FULL            .div = 1
#define HALF            .div = 2
#define UNIT            .div = 0
#define CHAIN           .chain = true
#define WHOLE           .whole = true

#define NEAREST         .minFilter = GL_NEAREST, .magFilter = GL_NEAREST
#define LINEAR          .minFilter = GL_LINEAR, .magFilter = GL_LINEAR
#define MIP_NEAREST     .minFilter = GL_NEAREST_MIPMAP_NEAREST, .magFilter = GL_NEAREST
#define MIP_LINEAR      .minFilter = GL_LINEAR_MIPMAP_LINEAR, .magFilter = GL_LINEAR

#define CLEAR(...)      .clear = {__VA_ARGS__}
#define FAR_DEPTH       CLEAR(65504.0f)     //< Max half float, beyond any far plane
#define NO_MOTION       CLEAR(65504.0f)     //< Max half float, not written by the geometry pass

static const target_desc_t TARGETS[R3D_TARGET_COUNT] = {
    [R3D_TARGET_SCENE_0]        = {RGBA16F,    FULL, LINEAR},
    [R3D_TARGET_SCENE_1]        = {RGBA16F,    FULL, LINEAR},
    [R3D_TARGET_ALBEDO]         = {RGB10A2,    FULL, NEAREST},
    [R3D_TARGET_NORMAL]         = {RG16,       FULL, NEAREST},
    [R3D_TARGET_GEOM_NORMAL]    = {RG16,       FULL, NEAREST},
    [R3D_TARGET_ORM]            = {RGBA8,      FULL, NEAREST},
    [R3D_TARGET_DEPTH]          = {R16F,       FULL, NEAREST, FAR_DEPTH},
    [R3D_TARGET_DEPTH_STENCIL]  = {D24S8,      FULL, NEAREST, CLEAR(1.0f, 0.0f)},
    [R3D_TARGET_RADIANCE]       = {RGBA16F,    FULL, NEAREST},
    [R3D_TARGET_SPECULAR]       = {RGBA16F,    FULL, NEAREST},
    [R3D_TARGET_DOF_COC]        = {R16F,       FULL, LINEAR},
    [R3D_TARGET_SMAA_EDGES]     = {RG8,        FULL, LINEAR},
    [R3D_TARGET_SMAA_BLEND]     = {RGBA8,      FULL, LINEAR},
    [R3D_TARGET_VELOCITY]       = {RG16F,      FULL, NEAREST, NO_MOTION},
    [R3D_TARGET_TAA_0]          = {RGBA16F,    FULL, LINEAR},
    [R3D_TARGET_TAA_1]          = {RGBA16F,    FULL, LINEAR},
    [R3D_TARGET_DEPTH_PYRAMID]  = {R16F,       HALF, CHAIN, MIP_NEAREST, FAR_DEPTH},
    [R3D_TARGET_SKY_MASK]       = {D16,        HALF, CHAIN, NEAREST, CLEAR(1.0f)},
    [R3D_TARGET_SELECTOR]       = {R8UI,       HALF, NEAREST},
    [R3D_TARGET_NORMAL_HALF]    = {RG16,       HALF, NEAREST},
    [R3D_TARGET_RADIANCE_HALF]  = {RGBA16F,    HALF, NEAREST},
    [R3D_TARGET_SPECULAR_HALF]  = {RGBA16F,    HALF, NEAREST},
    [R3D_TARGET_VFOG_RAD]       = {R11G11B10F, HALF, LINEAR},
    [R3D_TARGET_SSAO_0]         = {RG8,        HALF, NEAREST, CLEAR(1.0f)},
    [R3D_TARGET_SSAO_1]         = {RG8,        HALF, NEAREST, CLEAR(1.0f)},
    [R3D_TARGET_SSAO_DEPTH]     = {R16F,       HALF, CHAIN, MIP_NEAREST, FAR_DEPTH},
    [R3D_TARGET_SSAO_HISTORY_0] = {RG16F,      HALF, LINEAR, CLEAR(1.0f, 65504.0f)},
    [R3D_TARGET_SSAO_HISTORY_1] = {RG16F,      HALF, LINEAR, CLEAR(1.0f, 65504.0f)},
    [R3D_TARGET_SSGI_0]         = {RGBA16F,    HALF, LINEAR, CLEAR(0.0f, 0.0f, 0.0f, 1.0f)},
    [R3D_TARGET_SSGI_1]         = {RGBA16F,    HALF, LINEAR, CLEAR(0.0f, 0.0f, 0.0f, 1.0f)},
    [R3D_TARGET_SSGI_RADIANCE]  = {R11G11B10F, HALF, CHAIN, MIP_LINEAR},
    [R3D_TARGET_SSGI_DEPTH]     = {R16F,       HALF, CHAIN, MIP_LINEAR, FAR_DEPTH},
    [R3D_TARGET_SSR]            = {RGBA16F,    HALF, CHAIN, MIP_LINEAR},
    [R3D_TARGET_DOF_0]          = {RGBA16F,    HALF, LINEAR},
    [R3D_TARGET_DOF_1]          = {RGBA16F,    HALF, LINEAR},
    [R3D_TARGET_BLOOM]          = {RGBA16F,    HALF, CHAIN, MIP_LINEAR},
    [R3D_TARGET_LUMINANCE]      = {R16F,       HALF, CHAIN, NEAREST, WHOLE},
    [R3D_TARGET_EXPOSURE_0]     = {RG32F,      UNIT, NEAREST, CLEAR(1.0f, R3D_LOG018, 0.0f, 1.0f)},
    [R3D_TARGET_EXPOSURE_1]     = {RG32F,      UNIT, NEAREST, CLEAR(1.0f, R3D_LOG018, 0.0f, 1.0f)},
};

// ========================================
// SCREEN BUFFER FORMATS
// ========================================

static const target_desc_t SCREEN_BUFFER_FORMATS[] = {
    [R3D_SCREEN_BUFFER_FORMAT_RGBA16F]    = {RGBA16F},
    [R3D_SCREEN_BUFFER_FORMAT_RGBA8]      = {RGBA8},
    [R3D_SCREEN_BUFFER_FORMAT_R11G11B10F] = {R11G11B10F},
    [R3D_SCREEN_BUFFER_FORMAT_R16F]       = {R16F},
    [R3D_SCREEN_BUFFER_FORMAT_RG16F]      = {RG16F},
    [R3D_SCREEN_BUFFER_FORMAT_R8]         = {R8},
};

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static int level_size(int size, int level)
{
    return R3D_MAX(size >> level, 1);
}

/* Size of level 0 from a full resolution size */
static void base_size(const target_desc_t* desc, int fullW, int fullH, int* w, int* h)
{
    if (desc->div == 0) { *w = *h = 1; return; }
    *w = R3D_MAX(fullW / desc->div, 1);
    *h = R3D_MAX(fullH / desc->div, 1);
}

static int allocated_levels(const R3D_Viewport* viewport, r3d_target_t target)
{
    const target_desc_t* desc = &TARGETS[target];
    if (!desc->chain) return 1;

    int w = 0, h = 0;
    base_size(desc, viewport->capacityWidth, viewport->capacityHeight, &w, &h);
    return r3d_get_mip_levels_2d(w, h);
}

static GLuint alloc_target(R3D_Viewport* viewport, r3d_target_t target)
{
    const target_desc_t* desc = &TARGETS[target];

    int w = 0, h = 0;
    base_size(desc, viewport->capacityWidth, viewport->capacityHeight, &w, &h);
    int levels = allocated_levels(viewport, target);

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);

    for (int i = 0; i < levels; i++)
    {
        glTexImage2D(GL_TEXTURE_2D, i, desc->internalFormat, level_size(w, i), level_size(h, i), 0, desc->format, desc->type, NULL);
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, desc->minFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, desc->magFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    viewport->targets[target] = texture;
    viewport->readBase[target] = 0;
    viewport->readMax[target] = (uint8_t)(levels - 1);

    return texture;
}

static void set_read_levels(R3D_Viewport* viewport, r3d_target_t target, int base, int max)
{
    if (viewport->readBase[target] == base && viewport->readMax[target] == max) return;

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, r3d_viewport_target(viewport, target));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, base);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, max);
    glBindTexture(GL_TEXTURE_2D, 0);

    viewport->readBase[target] = (uint8_t)base;
    viewport->readMax[target] = (uint8_t)max;
}

static r3d_attachment_t make_attachment(R3D_Viewport* viewport, const r3d_target_attachment_t* a)
{
    r3d_attachment_t attachment = {
        .texture = r3d_viewport_target(viewport, a->target),
        .level = a->level,
        .load = a->load,
    };
    memcpy(attachment.clear, TARGETS[a->target].clear, sizeof(attachment.clear));
    return attachment;
}

static void delete_texture(GLuint* texture)
{
    if (*texture == 0) return;

    // Deleted names are reused, the caches must not keep them
    r3d_framebuffer_forget_texture(*texture);
    r3d_shader_forget_texture(*texture);
    glDeleteTextures(1, texture);
    *texture = 0;
}

static void release_targets(R3D_Viewport* viewport)
{
    for (int i = 0; i < R3D_TARGET_COUNT; i++)
    {
        delete_texture(&viewport->targets[i]);
    }
}

static void release_screen_buffer(r3d_viewport_screen_buffer_t* sb)
{
    delete_texture(&sb->textures[0]);
    delete_texture(&sb->textures[1]);
}

/* Size of a screen buffer from a full resolution size */
static void screen_buffer_size(const R3D_ScreenBuffer* buffer, int fullW, int fullH, int* w, int* h)
{
    *w = R3D_MAX(fullW >> buffer->scale, 1);
    *h = R3D_MAX(fullH >> buffer->scale, 1);
}

static GLuint alloc_screen_buffer_texture(const R3D_Viewport* viewport, const R3D_ScreenBuffer* buffer)
{
    const target_desc_t* desc = &SCREEN_BUFFER_FORMATS[buffer->format];
    bool mipmaps = (buffer->flags & R3D_SCREEN_BUFFER_MIPMAPS) != 0;
    bool nearest = (buffer->flags & R3D_SCREEN_BUFFER_NEAREST) != 0;

    GLenum magFilter = nearest ? GL_NEAREST : GL_LINEAR;
    GLenum minFilter = magFilter;
    if (mipmaps) minFilter = nearest ? GL_NEAREST_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR;

    int w = 0, h = 0;
    screen_buffer_size(buffer, viewport->capacityWidth, viewport->capacityHeight, &w, &h);
    int levels = mipmaps ? r3d_get_mip_levels_2d(w, h) : 1;

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);

    for (int i = 0; i < levels; i++)
    {
        glTexImage2D(GL_TEXTURE_2D, i, desc->internalFormat, level_size(w, i), level_size(h, i), 0, desc->format, desc->type, NULL);
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    // Content starts at zero
    r3d_framebuffer_t fb = {
        .color[0] = {.texture = texture, .load = R3D_LOAD_OP_CLEAR},
        .width = w, .height = h,
    };
    r3d_framebuffer_bind(&fb);

    return texture;
}

static void clear_screen_buffer_texture(const R3D_Viewport* viewport, const R3D_ScreenBuffer* buffer, GLuint texture)
{
    if (texture == 0) return;

    int w = 0, h = 0;
    screen_buffer_size(buffer, viewport->capacityWidth, viewport->capacityHeight, &w, &h);

    r3d_framebuffer_t fb = {
        .color[0] = {.texture = texture, .load = R3D_LOAD_OP_CLEAR},
        .width = w, .height = h,
    };
    r3d_framebuffer_bind(&fb);
}

/*
 * Size of the largest monitor in framebuffer pixels, never smaller than the current framebuffer.
 * Monitor sizes are in screen coordinates, hence the DPI scale (HiDPI / Retina).
 */
static void default_capacity(int* width, int* height)
{
    Vector2 dpi = GetWindowScaleDPI();
    int w = GetRenderWidth();
    int h = GetRenderHeight();

    for (int i = 0; i < GetMonitorCount(); i++)
    {
        w = R3D_MAX(w, (int)(GetMonitorWidth(i) * dpi.x + 0.5f));
        h = R3D_MAX(h, (int)(GetMonitorHeight(i) * dpi.y + 0.5f));
    }

    if (w <= 0 || h <= 0)
    {
        w = 1920;
        h = 1080;
    }

    if (R3D_HINT(R3D_HINT_DEFAULT_VIEWPORT_WIDTH) > 0) w = R3D_HINT(R3D_HINT_DEFAULT_VIEWPORT_WIDTH);
    if (R3D_HINT(R3D_HINT_DEFAULT_VIEWPORT_HEIGHT) > 0) h = R3D_HINT(R3D_HINT_DEFAULT_VIEWPORT_HEIGHT);

    *width = w;
    *height = h;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_viewport_init(void)
{
    int w = 0, h = 0;
    default_capacity(&w, &h);

    R3D_MOD_VIEWPORT.defaultViewport = r3d_viewport_create(w, h);
    return R3D_MOD_VIEWPORT.defaultViewport != NULL;
}

void r3d_viewport_quit(void)
{
    while (R3D_MOD_VIEWPORT.list != NULL)
    {
        r3d_viewport_destroy(R3D_MOD_VIEWPORT.list);
    }
    R3D_MOD_VIEWPORT.defaultViewport = NULL;
    r3d_temporal_quit();

    for (int i = 0; i < 2; i++)
    {
        delete_texture(&R3D_MOD_VIEWPORT.presentTextures[i]);
        R3D_MOD_VIEWPORT.presentWidth[i] = 0;
        R3D_MOD_VIEWPORT.presentHeight[i] = 0;
    }
}

R3D_Viewport* r3d_viewport_create(int capacityWidth, int capacityHeight)
{
    GLint maxTexSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);

    // Multiples of 16 keep the region/texture ratio exact over the first mip levels
    maxTexSize &= ~15;
    capacityWidth = R3D_MIN((capacityWidth + 15) & ~15, maxTexSize);
    capacityHeight = R3D_MIN((capacityHeight + 15) & ~15, maxTexSize);

    R3D_Viewport* viewport = r3d_zalloc(sizeof(*viewport));
    if (viewport == NULL) return NULL;

    viewport->settings = R3D_VIEWPORT_SETTINGS_BASE;
    viewport->environment = R3D_ENVIRONMENT_BASE;
    viewport->capacityWidth = capacityWidth;
    viewport->capacityHeight = capacityHeight;
    r3d_temporal_init(&viewport->temporal);

    viewport->next = R3D_MOD_VIEWPORT.list;
    R3D_MOD_VIEWPORT.list = viewport;

    return viewport;
}

void r3d_viewport_destroy(R3D_Viewport* viewport)
{
    R3D_Viewport** link = &R3D_MOD_VIEWPORT.list;
    while (*link != NULL && *link != viewport) link = &(*link)->next;
    if (*link == NULL) return;

    *link = viewport->next;

    for (int i = 0; i < R3D_SCREEN_SHADER_STAGE_COUNT; i++)
    {
        R3D_ARRAY_FREE(viewport->screenShaders[i]);
    }

    R3D_ARRAY_FOR_EACH(viewport->screenBuffers, r3d_viewport_screen_buffer_t, sb)
    {
        release_screen_buffer(sb);
    }
    R3D_ARRAY_FREE(viewport->screenBuffers);

    r3d_temporal_release(&viewport->temporal);
    release_targets(viewport);
    r3d_free(viewport);
}

float r3d_viewport_delta_time(const R3D_Viewport* viewport)
{
    double last = viewport->lastRenderTime;
    return (last > 0.0) ? (float)(GetTime() - last) : 0.0f;
}

void r3d_viewport_remove_screen_shader(const R3D_ScreenShader* shader)
{
    for (R3D_Viewport* viewport = R3D_MOD_VIEWPORT.list; viewport != NULL; viewport = viewport->next)
    {
        for (int i = 0; i < R3D_SCREEN_SHADER_STAGE_COUNT; i++)
        {
            // Compacts the chain, keeps the order
            size_t kept = 0;
            R3D_ARRAY_FOR_EACH(viewport->screenShaders[i], R3D_ScreenShader*, it)
            {
                if (*it != shader) viewport->screenShaders[i].data[kept++] = *it;
            }
            viewport->screenShaders[i].count = kept;
        }
    }
}

void r3d_viewport_remove_screen_buffer(const R3D_ScreenBuffer* buffer)
{
    for (R3D_Viewport* viewport = R3D_MOD_VIEWPORT.list; viewport != NULL; viewport = viewport->next)
    {
        size_t kept = 0;
        R3D_ARRAY_FOR_EACH(viewport->screenBuffers, r3d_viewport_screen_buffer_t, sb)
        {
            if (sb->buffer == buffer) release_screen_buffer(sb);
            else viewport->screenBuffers.data[kept++] = *sb;
        }
        viewport->screenBuffers.count = kept;
    }
}

// ========================================
// TARGET FUNCTIONS
// ========================================

GLuint r3d_viewport_target(R3D_Viewport* viewport, r3d_target_t target)
{
    R3D_ASSERT(target > R3D_TARGET_NONE && target < R3D_TARGET_COUNT);

    GLuint texture = viewport->targets[target];
    return texture ? texture : alloc_target(viewport, target);
}

GLuint r3d_viewport_target_if_exists(const R3D_Viewport* viewport, r3d_target_t target)
{
    if (target <= R3D_TARGET_NONE || target >= R3D_TARGET_COUNT) return 0;
    return viewport->targets[target];
}

void r3d_viewport_target_size(const R3D_Viewport* viewport, r3d_target_t target, int level, int* w, int* h)
{
    const target_desc_t* desc = &TARGETS[target];

    int baseW = 0, baseH = 0;
    base_size(desc, viewport->capacityWidth, viewport->capacityHeight, &baseW, &baseH);
    *w = level_size(baseW, level);
    *h = level_size(baseH, level);

    if (desc->whole || desc->div == 0) return;

    // Must match F_RegionSize() in 'ubo/frame.glsl', halving the render size gives another rounding
    *w = R3D_MAX((int)(*w * ((float)viewport->renderWidth / viewport->capacityWidth) + 1e-3f), 1);
    *h = R3D_MAX((int)(*h * ((float)viewport->renderHeight / viewport->capacityHeight) + 1e-3f), 1);
}

Vector2 r3d_viewport_target_texel(const R3D_Viewport* viewport, r3d_target_t target, int level)
{
    int baseW = 0, baseH = 0;
    base_size(&TARGETS[target], viewport->capacityWidth, viewport->capacityHeight, &baseW, &baseH);
    return (Vector2) {1.0f / level_size(baseW, level), 1.0f / level_size(baseH, level)};
}

int r3d_viewport_target_levels(const R3D_Viewport* viewport, r3d_target_t target)
{
    if (!TARGETS[target].chain) return 1;

    int w = 0, h = 0;
    r3d_viewport_target_size(viewport, target, 0, &w, &h);
    return R3D_MIN(r3d_get_mip_levels_2d(w, h), allocated_levels(viewport, target));
}

void r3d_viewport_target_read_level(R3D_Viewport* viewport, r3d_target_t target, int level)
{
    set_read_levels(viewport, target, level, level);
}

void r3d_viewport_target_read_all(R3D_Viewport* viewport, r3d_target_t target)
{
    set_read_levels(viewport, target, 0, allocated_levels(viewport, target) - 1);
}

void r3d_viewport_target_gen_mipmaps(R3D_Viewport* viewport, r3d_target_t target)
{
    r3d_viewport_target_read_all(viewport, target);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, r3d_viewport_target(viewport, target));
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void r3d_viewport_bind_targets(R3D_Viewport* viewport, const r3d_target_pass_t* pass)
{
    r3d_framebuffer_t fb = {.stencilLoad = pass->stencilLoad};

    for (int i = 0; i < R3D_FRAMEBUFFER_MAX_COLORS && pass->color[i].target != R3D_TARGET_NONE; i++)
    {
        fb.color[i] = make_attachment(viewport, &pass->color[i]);
    }

    if (pass->depth.target != R3D_TARGET_NONE)
    {
        fb.depth = make_attachment(viewport, &pass->depth);
    }

    const r3d_target_attachment_t* first = (pass->color[0].target != R3D_TARGET_NONE) ? &pass->color[0] : &pass->depth;
    r3d_viewport_target_size(viewport, first->target, first->level, &fb.width, &fb.height);

    r3d_framebuffer_bind(&fb);
}

GLuint r3d_viewport_present_texture(int index, int width, int height)
{
    GLuint* texture = &R3D_MOD_VIEWPORT.presentTextures[index];
    int* allocW = &R3D_MOD_VIEWPORT.presentWidth[index];
    int* allocH = &R3D_MOD_VIEWPORT.presentHeight[index];

    if (*texture != 0 && width <= *allocW && height <= *allocH)
    {
        return *texture;
    }

    // Only grows, rounded up to limit reallocations while a window is resized
    GLint maxTexSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);

    int w = R3D_MIN((R3D_MAX(width, *allocW) + 15) & ~15, maxTexSize);
    int h = R3D_MIN((R3D_MAX(height, *allocH) + 15) & ~15, maxTexSize);

    if (*texture == 0)
    {
        glGenTextures(1, texture);
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, *texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB10_A2, w, h, 0, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    *allocW = w;
    *allocH = h;

    return *texture;
}

// ========================================
// SCREEN BUFFER FUNCTIONS
// ========================================

int r3d_viewport_screen_buffer(R3D_Viewport* viewport, const R3D_ScreenBuffer* buffer)
{
    int index = 0;
    while (index < (int)viewport->screenBuffers.count && viewport->screenBuffers.data[index].buffer != buffer) index++;

    if (index == (int)viewport->screenBuffers.count)
    {
        r3d_viewport_screen_buffer_t entry = {.buffer = buffer};
        R3D_ARRAY_PUSH(viewport->screenBuffers, entry);
    }

    r3d_viewport_screen_buffer_t* sb = &viewport->screenBuffers.data[index];

    if (sb->textures[sb->current] == 0)
    {
        sb->textures[sb->current] = alloc_screen_buffer_texture(viewport, buffer);
        sb->renderWidth = viewport->renderWidth;
        sb->renderHeight = viewport->renderHeight;
    }

    // The content no longer matches the rendered region
    if (sb->renderWidth != viewport->renderWidth || sb->renderHeight != viewport->renderHeight)
    {
        clear_screen_buffer_texture(viewport, buffer, sb->textures[0]);
        clear_screen_buffer_texture(viewport, buffer, sb->textures[1]);
        sb->renderWidth = viewport->renderWidth;
        sb->renderHeight = viewport->renderHeight;
    }

    return index;
}

void r3d_viewport_screen_buffer_size(const R3D_Viewport* viewport, const R3D_ScreenBuffer* buffer, int* w, int* h)
{
    screen_buffer_size(buffer, viewport->renderWidth, viewport->renderHeight, w, h);
}

int r3d_viewport_screen_buffer_bind(R3D_Viewport* viewport, int index, bool pingPong)
{
    r3d_viewport_screen_buffer_t* sb = &viewport->screenBuffers.data[index];

    int written = pingPong ? 1 - sb->current : sb->current;
    if (sb->textures[written] == 0)
    {
        sb->textures[written] = alloc_screen_buffer_texture(viewport, sb->buffer);
    }

    r3d_framebuffer_t fb = {
        .color[0] = {.texture = sb->textures[written], .load = R3D_LOAD_OP_DONT_CARE},
    };
    r3d_viewport_screen_buffer_size(viewport, sb->buffer, &fb.width, &fb.height);
    r3d_framebuffer_bind(&fb);

    return written;
}

void r3d_viewport_screen_buffer_commit(R3D_Viewport* viewport, int index, int written)
{
    r3d_viewport_screen_buffer_t* sb = &viewport->screenBuffers.data[index];
    sb->current = written;

    if (sb->buffer->flags & R3D_SCREEN_BUFFER_MIPMAPS)
    {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sb->textures[written]);
        glGenerateMipmap(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
}
