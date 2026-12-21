/* r3d_pipeline.c -- Internal R3D pipeline state module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_pipeline.h"
#include <r3d_config.h>
#include <string.h>

#include "../common/r3d_helper.h"

// ========================================
// MODULE STATE
// ========================================

/*
 * Last state sent to OpenGL. Invalidation fills it with 0xFF bytes,
 * values that never match a real state, so everything is sent again.
 */
typedef struct {
    uint8_t depthTest;
    GLenum depthFunc;
    uint8_t depthMask;
    uint8_t depthClamp;
    uint8_t clipDistance;
    float rangeNear, rangeFar;
    uint8_t offset;
    float offsetFactor, offsetUnits;

    uint8_t stencilTest;
    GLenum stencilFunc;
    GLint stencilRef;
    GLuint stencilReadMask;
    GLuint stencilWriteMask;
    GLenum stencilOpFail, stencilOpZFail, stencilOpPass;

    uint8_t blend;
    GLenum blendEquation;
    GLenum srcRGB, dstRGB, srcAlpha, dstAlpha;

    uint8_t cull;
    GLenum cullFace;

    uint32_t colorMaskOff;

    uint8_t scissorTest;
    GLint scissor[4];
} gl_state_t;

static gl_state_t G_state;
static r3d_pipeline_t G_current;    //< Last applied pipeline
static bool G_hasCurrent;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static void set_cap(GLenum cap, uint8_t* cached, bool enabled)
{
    if (*cached == enabled) return;
    *cached = enabled;
    if (enabled) glEnable(cap);
    else glDisable(cap);
}

static void set_polygon_offset(bool enabled)
{
    if (G_state.offset == enabled) return;
    G_state.offset = enabled;

    if (enabled)
    {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glEnable(GL_POLYGON_OFFSET_LINE);
        glEnable(GL_POLYGON_OFFSET_POINT);
    }
    else
    {
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisable(GL_POLYGON_OFFSET_LINE);
        glDisable(GL_POLYGON_OFFSET_POINT);
    }
}

static void set_depth_mask(bool write)
{
    if (G_state.depthMask == write) return;
    G_state.depthMask = write;
    glDepthMask(write);
}

static void set_stencil_write_mask(GLuint mask)
{
    if (G_state.stencilWriteMask == mask) return;
    G_state.stencilWriteMask = mask;
    glStencilMask(mask);
}

static void set_color_mask_off(uint32_t maskOff)
{
    if (G_state.colorMaskOff == maskOff) return;

    for (int i = 0; i < 8; i++)
    {
        uint32_t prev = (G_state.colorMaskOff >> (4 * i)) & 0xF;
        uint32_t next = (maskOff >> (4 * i)) & 0xF;
        if (prev == next) continue;
        glColorMaski(i, !(next & 1), !(next & 2), !(next & 4), !(next & 8));
    }

    G_state.colorMaskOff = maskOff;
}

static GLenum gl_compare(R3D_CompareMode mode)
{
    switch (mode)
    {
    case R3D_COMPARE_LESS:     return GL_LESS;
    case R3D_COMPARE_LEQUAL:   return GL_LEQUAL;
    case R3D_COMPARE_EQUAL:    return GL_EQUAL;
    case R3D_COMPARE_GREATER:  return GL_GREATER;
    case R3D_COMPARE_GEQUAL:   return GL_GEQUAL;
    case R3D_COMPARE_NOTEQUAL: return GL_NOTEQUAL;
    case R3D_COMPARE_NEVER:    return GL_NEVER;
    case R3D_COMPARE_ALWAYS:
    default: break;
    }
    return GL_ALWAYS;
}

static GLenum gl_stencil_op(R3D_StencilOp op)
{
    switch (op)
    {
    case R3D_STENCIL_ZERO:    return GL_ZERO;
    case R3D_STENCIL_REPLACE: return GL_REPLACE;
    case R3D_STENCIL_INCR:    return GL_INCR;
    case R3D_STENCIL_DECR:    return GL_DECR;
    case R3D_STENCIL_KEEP:
    default: break;
    }
    return GL_KEEP;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_pipeline_init(void)
{
    r3d_pipeline_invalidate();
    return true;
}

void r3d_pipeline_quit(void)
{
}

void r3d_pipeline_apply(const r3d_pipeline_t* pipeline)
{
    G_current = *pipeline;
    G_hasCurrent = true;

    /* --- Depth --- */

    const r3d_pipeline_depth_t* depth = &pipeline->depth;

    bool depthTest = (depth->func != GL_NONE) || depth->write;
    set_cap(GL_DEPTH_TEST, &G_state.depthTest, depthTest);

    GLenum depthFunc = (depth->func != GL_NONE) ? depth->func : GL_ALWAYS;
    if (depthTest && G_state.depthFunc != depthFunc)
    {
        G_state.depthFunc = depthFunc;
        glDepthFunc(depthFunc);
    }

    set_depth_mask(depth->write);

    bool defaultRange = (depth->rangeNear == 0.0f && depth->rangeFar == 0.0f);
    float rangeNear = defaultRange ? 0.0f : depth->rangeNear;
    float rangeFar = defaultRange ? 1.0f : depth->rangeFar;
    if (G_state.rangeNear != rangeNear || G_state.rangeFar != rangeFar)
    {
        G_state.rangeNear = rangeNear;
        G_state.rangeFar = rangeFar;
        glDepthRange(rangeNear, rangeFar);
    }

    set_cap(GL_DEPTH_CLAMP, &G_state.depthClamp, depth->clamp);
    set_cap(GL_CLIP_DISTANCE0, &G_state.clipDistance, depth->clipDistance);

    bool offset = (depth->offsetFactor != 0.0f || depth->offsetUnits != 0.0f);
    set_polygon_offset(offset);
    if (offset && (G_state.offsetFactor != depth->offsetFactor || G_state.offsetUnits != depth->offsetUnits))
    {
        G_state.offsetFactor = depth->offsetFactor;
        G_state.offsetUnits = depth->offsetUnits;
        glPolygonOffset(depth->offsetFactor, depth->offsetUnits);
    }

    /* --- Stencil --- */

    const r3d_pipeline_stencil_t* stencil = &pipeline->stencil;

    bool stencilTest = (stencil->func != GL_NONE);
    set_cap(GL_STENCIL_TEST, &G_state.stencilTest, stencilTest);

    if (stencilTest)
    {
        if (G_state.stencilFunc != stencil->func || G_state.stencilRef != stencil->ref || G_state.stencilReadMask != stencil->readMask)
        {
            G_state.stencilFunc = stencil->func;
            G_state.stencilRef = stencil->ref;
            G_state.stencilReadMask = stencil->readMask;
            glStencilFunc(stencil->func, stencil->ref, stencil->readMask);
        }

        if (G_state.stencilOpFail != stencil->opFail || G_state.stencilOpZFail != stencil->opZFail || G_state.stencilOpPass != stencil->opPass)
        {
            G_state.stencilOpFail = stencil->opFail;
            G_state.stencilOpZFail = stencil->opZFail;
            G_state.stencilOpPass = stencil->opPass;
            glStencilOp(stencil->opFail, stencil->opZFail, stencil->opPass);
        }

        set_stencil_write_mask(stencil->writeMask);
    }

    /* --- Blend --- */

    const r3d_pipeline_blend_t* blend = &pipeline->blend;

    set_cap(GL_BLEND, &G_state.blend, blend->enabled);

    if (blend->enabled)
    {
        if (G_state.blendEquation != GL_FUNC_ADD)
        {
            G_state.blendEquation = GL_FUNC_ADD;
            glBlendEquation(GL_FUNC_ADD);
        }

        if (G_state.srcRGB != blend->srcRGB || G_state.dstRGB != blend->dstRGB
        ||  G_state.srcAlpha != blend->srcAlpha || G_state.dstAlpha != blend->dstAlpha)
        {
            G_state.srcRGB = blend->srcRGB;
            G_state.dstRGB = blend->dstRGB;
            G_state.srcAlpha = blend->srcAlpha;
            G_state.dstAlpha = blend->dstAlpha;
            glBlendFuncSeparate(blend->srcRGB, blend->dstRGB, blend->srcAlpha, blend->dstAlpha);
        }
    }

    /* --- Rasterizer --- */

    bool cull = (pipeline->cull != GL_NONE);
    set_cap(GL_CULL_FACE, &G_state.cull, cull);

    if (cull && G_state.cullFace != pipeline->cull)
    {
        G_state.cullFace = pipeline->cull;
        glCullFace(pipeline->cull);
    }

    set_color_mask_off(pipeline->colorMaskOff);
    set_cap(GL_SCISSOR_TEST, &G_state.scissorTest, pipeline->scissor);
}

void r3d_pipeline_set_scissor(int x, int y, int w, int h)
{
    GLint* s = G_state.scissor;
    if (s[0] == x && s[1] == y && s[2] == w && s[3] == h) return;

    s[0] = x, s[1] = y, s[2] = w, s[3] = h;
    glScissor(x, y, w, h);
}

void r3d_pipeline_begin_clear(void)
{
    set_depth_mask(true);
    set_stencil_write_mask(0xFF);
    set_color_mask_off(0);
    set_cap(GL_SCISSOR_TEST, &G_state.scissorTest, false);
}

void r3d_pipeline_clear_area(int x, int y, int w, int h)
{
    r3d_pipeline_set_scissor(x, y, w, h);
    set_cap(GL_SCISSOR_TEST, &G_state.scissorTest, true);
}

void r3d_pipeline_end_clear(void)
{
    if (G_hasCurrent) r3d_pipeline_apply(&G_current);
}

void r3d_pipeline_invalidate(void)
{
    memset(&G_state, 0xFF, sizeof(G_state));
    G_hasCurrent = false;
}

void r3d_pipeline_reset(void)
{
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_DEPTH_CLAMP);
    glDisable(GL_CLIP_DISTANCE0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_POLYGON_OFFSET_LINE);
    glDisable(GL_POLYGON_OFFSET_POINT);
    glEnable(GL_CULL_FACE);
    glEnable(GL_BLEND);

    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDepthRange(0.0, 1.0);
    glStencilMask(0xFF);
    glCullFace(GL_BACK);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    r3d_pipeline_invalidate();
}

// ========================================
// MATERIAL CONVERSIONS
// ========================================

r3d_pipeline_depth_t r3d_pipeline_depth(R3D_DepthState state, bool write)
{
    return (r3d_pipeline_depth_t) {
        .func = gl_compare(state.mode),
        .write = write,
        .rangeNear = state.rangeNear,
        .rangeFar = state.rangeFar,
        .offsetFactor = state.offsetFactor,
        .offsetUnits = state.offsetUnits,
    };
}

r3d_pipeline_stencil_t r3d_pipeline_stencil(R3D_StencilState state)
{
    return (r3d_pipeline_stencil_t) {
        .func = gl_compare(state.mode),
        .ref = state.ref,
        .readMask = state.mask,
        .writeMask = 0xFF,
        .opFail = gl_stencil_op(state.opFail),
        .opZFail = gl_stencil_op(state.opZFail),
        .opPass = gl_stencil_op(state.opPass),
    };
}

r3d_pipeline_blend_t r3d_pipeline_blend(R3D_BlendMode mode)
{
    // Alpha always accumulates coverage with "over" compositing, or is kept as is,
    // so transparent backgrounds and forward-blended objects compose correctly.

    switch (mode)
    {
    case R3D_BLEND_ALPHA:
        return (r3d_pipeline_blend_t) {true, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA};
    case R3D_BLEND_ADDITIVE:
        return (r3d_pipeline_blend_t) {true, GL_ONE, GL_ONE, GL_ZERO, GL_ONE};
    case R3D_BLEND_ADD_ALPHA:
        return (r3d_pipeline_blend_t) {true, GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE};
    case R3D_BLEND_MULTIPLY:
        return (r3d_pipeline_blend_t) {true, GL_DST_COLOR, GL_ZERO, GL_ZERO, GL_ONE};
    case R3D_BLEND_PREMULTIPLIED_ALPHA:
        return (r3d_pipeline_blend_t) {true, GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA};
    default:
        break;
    }

    return (r3d_pipeline_blend_t) {0};
}

GLenum r3d_pipeline_cull(R3D_CullMode mode)
{
    switch (mode)
    {
    case R3D_CULL_BACK:  return GL_BACK;
    case R3D_CULL_FRONT: return GL_FRONT;
    case R3D_CULL_NONE:
    default: break;
    }
    return GL_NONE;
}

GLenum r3d_pipeline_shadow_cull(R3D_ShadowCastMode castMode, R3D_CullMode cullMode)
{
    switch (castMode)
    {
    case R3D_SHADOW_CAST_ON_AUTO:
    case R3D_SHADOW_CAST_ONLY_AUTO:
        return r3d_pipeline_cull(cullMode);
    case R3D_SHADOW_CAST_ON_FRONT_SIDE:
    case R3D_SHADOW_CAST_ONLY_FRONT_SIDE:
        return GL_BACK;
    case R3D_SHADOW_CAST_ON_BACK_SIDE:
    case R3D_SHADOW_CAST_ONLY_BACK_SIDE:
        return GL_FRONT;
    case R3D_SHADOW_CAST_ON_DOUBLE_SIDED:
    case R3D_SHADOW_CAST_ONLY_DOUBLE_SIDED:
    default: break;
    }
    return GL_NONE;
}
