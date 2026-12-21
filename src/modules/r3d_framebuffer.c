/* r3d_framebuffer.c -- Internal R3D framebuffer module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_framebuffer.h"
#include <r3d_config.h>
#include <raylib.h>
#include <string.h>

#include "../common/r3d_helper.h"
#include "../common/r3d_hash.h"
#include "./r3d_pipeline.h"

// ========================================
// CONSTANTS
// ========================================

#define CACHE_SIZE      256
#define UNKNOWN_FBO     ((GLuint)-1)

// ========================================
// TYPES
// ========================================

typedef enum {
    CLEAR_FLOAT,
    CLEAR_INT,
    CLEAR_UINT,
} clear_type_t;

typedef struct {
    GLuint texture;
    GLenum target;
    int level;
    int layer;
} attachment_key_t;

typedef struct {
    attachment_key_t color[R3D_FRAMEBUFFER_MAX_COLORS];
    attachment_key_t depth;
} framebuffer_key_t;

typedef struct {
    framebuffer_key_t key;
    uint32_t hash;
    uint32_t lastUse;   //< 0 = free slot
    GLuint fbo;
    int colorCount;
    clear_type_t colorClear[R3D_FRAMEBUFFER_MAX_COLORS];
    bool hasStencil;
} framebuffer_entry_t;

// ========================================
// MODULE STATE
// ========================================

static struct {
    framebuffer_entry_t cache[CACHE_SIZE];
    framebuffer_entry_t scratch;
    uint32_t useCounter;
    GLuint bound;
    GLint savedViewport[4];
    GLint savedFbo;
    int saveDepth;
} G;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static GLenum query_internal_format(const r3d_attachment_t* a)
{
    GLenum bindTarget = GL_TEXTURE_2D;
    GLenum queryTarget = GL_TEXTURE_2D;

    if (a->target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && a->target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z)
    {
        bindTarget = GL_TEXTURE_CUBE_MAP;
        queryTarget = a->target;
    }
    else if (a->target == GL_TEXTURE_2D_ARRAY || a->target == GL_TEXTURE_CUBE_MAP_ARRAY)
    {
        bindTarget = queryTarget = a->target;
    }

    GLint format = 0;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(bindTarget, a->texture);
    glGetTexLevelParameteriv(queryTarget, a->level, GL_TEXTURE_INTERNAL_FORMAT, &format);
    glBindTexture(bindTarget, 0);

    return (GLenum)format;
}

static clear_type_t get_clear_type(GLenum format)
{
    switch (format)
    {
    case GL_R8UI: case GL_RG8UI: case GL_RGB8UI: case GL_RGBA8UI:
    case GL_R16UI: case GL_RG16UI: case GL_RGB16UI: case GL_RGBA16UI:
    case GL_R32UI: case GL_RG32UI: case GL_RGB32UI: case GL_RGBA32UI:
        return CLEAR_UINT;
    case GL_R8I: case GL_RG8I: case GL_RGB8I: case GL_RGBA8I:
    case GL_R16I: case GL_RG16I: case GL_RGB16I: case GL_RGBA16I:
    case GL_R32I: case GL_RG32I: case GL_RGB32I: case GL_RGBA32I:
        return CLEAR_INT;
    default:
        break;
    }
    return CLEAR_FLOAT;
}

static void attach(GLenum point, const r3d_attachment_t* a)
{
    if (a->target == GL_TEXTURE_2D_ARRAY || a->target == GL_TEXTURE_CUBE_MAP_ARRAY)
    {
        glFramebufferTextureLayer(GL_FRAMEBUFFER, point, a->texture, a->level, a->layer);
    }
    else
    {
        GLenum target = a->target ? a->target : GL_TEXTURE_2D;
        glFramebufferTexture2D(GL_FRAMEBUFFER, point, target, a->texture, a->level);
    }
}

static framebuffer_key_t make_key(const r3d_framebuffer_t* fb)
{
    framebuffer_key_t key;
    memset(&key, 0, sizeof(key));

    for (int i = 0; i < R3D_FRAMEBUFFER_MAX_COLORS && fb->color[i].texture != 0; i++)
    {
        const r3d_attachment_t* a = &fb->color[i];
        key.color[i] = (attachment_key_t) {a->texture, a->target, a->level, a->layer};
    }

    if (fb->depth.texture != 0)
    {
        const r3d_attachment_t* a = &fb->depth;
        key.depth = (attachment_key_t) {a->texture, a->target, a->level, a->layer};
    }

    return key;
}

/* Creates the FBO of an entry from a description, leaves it bound */
static void create_fbo(framebuffer_entry_t* e, const r3d_framebuffer_t* fb)
{
    glGenFramebuffers(1, &e->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, e->fbo);
    G.bound = e->fbo;

    GLenum drawBuffers[R3D_FRAMEBUFFER_MAX_COLORS];
    e->colorCount = 0;

    for (int i = 0; i < R3D_FRAMEBUFFER_MAX_COLORS && fb->color[i].texture != 0; i++)
    {
        attach(GL_COLOR_ATTACHMENT0 + i, &fb->color[i]);
        e->colorClear[i] = get_clear_type(query_internal_format(&fb->color[i]));
        drawBuffers[i] = GL_COLOR_ATTACHMENT0 + i;
        e->colorCount++;
    }

    e->hasStencil = false;
    if (fb->depth.texture != 0)
    {
        GLenum format = query_internal_format(&fb->depth);
        e->hasStencil = (format == GL_DEPTH24_STENCIL8 || format == GL_DEPTH32F_STENCIL8);
        attach(e->hasStencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, &fb->depth);
    }

    if (e->colorCount > 0)
    {
        glDrawBuffers(e->colorCount, drawBuffers);
    }
    else
    {
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
    }

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        R3D_TRACELOG(LOG_ERROR, "Framebuffer incomplete (status: 0x%04x)", status);
    }
}

static void destroy_entry(framebuffer_entry_t* e)
{
    if (e->fbo == 0) return;
    if (G.bound == e->fbo) G.bound = UNKNOWN_FBO;
    glDeleteFramebuffers(1, &e->fbo);
    memset(e, 0, sizeof(*e));
}

static framebuffer_entry_t* get_cached(const r3d_framebuffer_t* fb)
{
    framebuffer_key_t key = make_key(fb);
    uint32_t hash = r3d_hash_fnv1a_32(&key, sizeof(key));

    framebuffer_entry_t* slot = NULL;

    for (int i = 0; i < CACHE_SIZE; i++)
    {
        framebuffer_entry_t* e = &G.cache[i];

        if (e->lastUse == 0)
        {
            if (slot == NULL || slot->lastUse != 0) slot = e;
            continue;
        }

        if (e->hash == hash && memcmp(&e->key, &key, sizeof(key)) == 0)
        {
            e->lastUse = ++G.useCounter;
            return e;
        }

        // Least recently used, unless a free slot was found
        if (slot == NULL || (slot->lastUse != 0 && e->lastUse < slot->lastUse))
        {
            slot = e;
        }
    }

    destroy_entry(slot);
    create_fbo(slot, fb);

    slot->key = key;
    slot->hash = hash;
    slot->lastUse = ++G.useCounter;

    return slot;
}

static bool uses_texture(const framebuffer_entry_t* e, GLuint texture)
{
    if (e->key.depth.texture == texture) return true;
    for (int i = 0; i < e->colorCount; i++)
    {
        if (e->key.color[i].texture == texture) return true;
    }
    return false;
}

static framebuffer_entry_t* get_scratch(const r3d_framebuffer_t* fb)
{
    framebuffer_entry_t* e = &G.scratch;
    framebuffer_key_t key = make_key(fb);

    // Bakes mostly go through the layers and levels of a single texture
    bool sameTexture = (e->fbo != 0 && e->colorCount == 1 && key.color[1].texture == 0)
        && (key.depth.texture == 0 && e->key.depth.texture == 0)
        && (key.color[0].texture == e->key.color[0].texture && key.color[0].target == e->key.color[0].target);

    if (sameTexture)
    {
        r3d_framebuffer_bind_external(e->fbo);
        attach(GL_COLOR_ATTACHMENT0, &fb->color[0]);
    }
    else
    {
        destroy_entry(e);
        create_fbo(e, fb);
    }

    e->key = key;

    return e;
}

static void begin_clear(const r3d_framebuffer_t* fb)
{
    r3d_pipeline_begin_clear();
    if (fb->clearArea) r3d_pipeline_clear_area(fb->x, fb->y, fb->width, fb->height);
}

static void apply_load_ops(const framebuffer_entry_t* e, const r3d_framebuffer_t* fb)
{
    bool clearDepth = (fb->depth.texture != 0 && fb->depth.load == R3D_LOAD_OP_CLEAR);
    bool clearStencil = (e->hasStencil && fb->stencilLoad == R3D_LOAD_OP_CLEAR);
    bool prepared = false;

    for (int i = 0; i < e->colorCount; i++)
    {
        const r3d_attachment_t* a = &fb->color[i];
        if (a->load != R3D_LOAD_OP_CLEAR) continue;

        if (!prepared) begin_clear(fb), prepared = true;

        switch (e->colorClear[i])
        {
        case CLEAR_FLOAT:
            glClearBufferfv(GL_COLOR, i, a->clear);
            break;
        case CLEAR_INT:
            glClearBufferiv(GL_COLOR, i, (GLint[4]) {(GLint)a->clear[0], (GLint)a->clear[1], (GLint)a->clear[2], (GLint)a->clear[3]});
            break;
        case CLEAR_UINT:
            glClearBufferuiv(GL_COLOR, i, (GLuint[4]) {(GLuint)a->clear[0], (GLuint)a->clear[1], (GLuint)a->clear[2], (GLuint)a->clear[3]});
            break;
        }
    }

    if (!clearDepth && !clearStencil)
    {
        if (prepared) r3d_pipeline_end_clear();
        return;
    }

    if (!prepared) begin_clear(fb);

    float depth = fb->depth.clear[0];
    GLint stencil = (GLint)fb->depth.clear[1];

    if (clearDepth && clearStencil) glClearBufferfi(GL_DEPTH_STENCIL, 0, depth, stencil);
    else if (clearDepth) glClearBufferfv(GL_DEPTH, 0, &depth);
    else glClearBufferiv(GL_STENCIL, 0, &stencil);

    r3d_pipeline_end_clear();
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_framebuffer_init(void)
{
    memset(&G, 0, sizeof(G));
    G.bound = UNKNOWN_FBO;
    return true;
}

void r3d_framebuffer_quit(void)
{
    for (int i = 0; i < CACHE_SIZE; i++) destroy_entry(&G.cache[i]);
    destroy_entry(&G.scratch);
}

void r3d_framebuffer_bind(const r3d_framebuffer_t* framebuffer)
{
    R3D_ASSERT(framebuffer->color[0].texture != 0 || framebuffer->depth.texture != 0);

    framebuffer_entry_t* e = framebuffer->uncached ? get_scratch(framebuffer) : get_cached(framebuffer);

    if (G.bound != e->fbo)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, e->fbo);
        G.bound = e->fbo;
    }

    glViewport(framebuffer->x, framebuffer->y, framebuffer->width, framebuffer->height);
    apply_load_ops(e, framebuffer);
}

void r3d_framebuffer_bind_external(GLuint fbo)
{
    if (G.bound == fbo) return;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    G.bound = fbo;
}

void r3d_framebuffer_copy_layers(const r3d_framebuffer_copy_t* copy)
{
    r3d_framebuffer_save_state();
    glActiveTexture(GL_TEXTURE0);

    for (int level = 0; level < copy->levels; level++)
    {
        int size = R3D_MAX(copy->size >> level, 1);

        for (int layer = 0; layer < copy->layers; layer++)
        {
            r3d_attachment_t src = {.texture = copy->src, .target = copy->target, .level = level, .layer = layer};
            r3d_framebuffer_t fb = {.width = size, .height = size, .uncached = true};

            if (copy->depth) fb.depth = src;
            else fb.color[0] = src;

            r3d_framebuffer_bind(&fb);
            glBindTexture(copy->target, copy->dst);
            glCopyTexSubImage3D(copy->target, level, 0, 0, layer, 0, 0, size, size);
        }
    }

    glBindTexture(copy->target, 0);
    r3d_framebuffer_restore_state();
}

void r3d_framebuffer_forget_texture(GLuint texture)
{
    if (texture == 0) return;

    for (int i = 0; i < CACHE_SIZE; i++)
    {
        framebuffer_entry_t* e = &G.cache[i];
        if (e->lastUse != 0 && uses_texture(e, texture)) destroy_entry(e);
    }

    if (G.scratch.fbo != 0 && uses_texture(&G.scratch, texture)) destroy_entry(&G.scratch);
}

void r3d_framebuffer_save_state(void)
{
    if (G.saveDepth++ > 0) return;

    glGetIntegerv(GL_VIEWPORT, G.savedViewport);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &G.savedFbo);
    G.bound = (GLuint)G.savedFbo;
}

void r3d_framebuffer_restore_state(void)
{
    R3D_ASSERT(G.saveDepth > 0);
    if (--G.saveDepth > 0) return;

    r3d_framebuffer_bind_external((GLuint)G.savedFbo);
    glViewport(G.savedViewport[0], G.savedViewport[1], G.savedViewport[2], G.savedViewport[3]);
}
