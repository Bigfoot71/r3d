/* r3d_pipeline.h -- Internal R3D pipeline state module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_PIPELINE_H
#define R3D_MODULE_PIPELINE_H

#include <r3d/r3d_material.h>
#include <r3d/r3d_mesh.h>
#include <stdint.h>
#include <glad.h>

// ========================================
// PIPELINE STATE
// ========================================

typedef struct {
    GLenum func;                        //< Depth test function, GL_NONE disables the test
    bool write;                         //< Depth write (enables the test with GL_ALWAYS if func is GL_NONE)
    float rangeNear, rangeFar;          //< Depth range, both zero means [0, 1]
    float offsetFactor, offsetUnits;    //< Polygon offset, both zero disables it
    bool clamp;                         //< Clamps the depth instead of clipping on the near and far planes
    bool clipDistance;                  //< Clips with gl_ClipDistance[0]
} r3d_pipeline_depth_t;

typedef struct {
    GLenum func;                        //< Stencil test function, GL_NONE disables the test
    uint8_t ref;
    uint8_t readMask;
    uint8_t writeMask;
    GLenum opFail, opZFail, opPass;
} r3d_pipeline_stencil_t;

typedef struct {
    bool enabled;
    GLenum srcRGB, dstRGB;              //< Equation is always GL_FUNC_ADD
    GLenum srcAlpha, dstAlpha;
} r3d_pipeline_blend_t;

typedef struct {
    r3d_pipeline_depth_t depth;
    r3d_pipeline_stencil_t stencil;
    r3d_pipeline_blend_t blend;
    GLenum cull;                        //< Culled faces, GL_NONE disables culling
    uint32_t colorMaskOff;              //< Disabled color channels, 4 bits (RGBA) per attachment
    bool scissor;                       //< Scissor test, see r3d_pipeline_set_scissor()
} r3d_pipeline_t;

// ========================================
// HELPER MACROS
// ========================================

/* Bits of colorMaskOff disabling the given channels of an attachment */
#define R3D_COLOR_MASK_OFF(attachment, r, g, b, a) \
    ((uint32_t)(((r) ? 1 : 0) | ((g) ? 2 : 0) | ((b) ? 4 : 0) | ((a) ? 8 : 0)) << (4 * (attachment)))

#define R3D_BLEND_ADD   {.enabled = true, .srcRGB = GL_ONE, .dstRGB = GL_ONE, .srcAlpha = GL_ONE, .dstAlpha = GL_ONE}
#define R3D_BLEND_MIX   {.enabled = true, .srcRGB = GL_SRC_ALPHA, .dstRGB = GL_ONE_MINUS_SRC_ALPHA, .srcAlpha = GL_ONE, .dstAlpha = GL_ONE_MINUS_SRC_ALPHA}

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_pipeline_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_pipeline_quit(void);

/* Applies a complete pipeline state, only the differences reach OpenGL */
void r3d_pipeline_apply(const r3d_pipeline_t* pipeline);

/* Sets the scissor rectangle, used when the pipeline enables the scissor test */
void r3d_pipeline_set_scissor(int x, int y, int w, int h);

/* Enables every write mask and disables the scissor test, so that clears affect everything */
void r3d_pipeline_begin_clear(void);

/* Limits the following clears to a rectangle, after r3d_pipeline_begin_clear() */
void r3d_pipeline_clear_area(int x, int y, int w, int h);

/* Restores the state of the last applied pipeline after clears */
void r3d_pipeline_end_clear(void);

/* Forgets the known state, to call when something else may have changed it (e.g. raylib) */
void r3d_pipeline_invalidate(void);

/* Restores the state expected by raylib and forgets the known state */
void r3d_pipeline_reset(void);

// ========================================
// MATERIAL CONVERSIONS
// ========================================

r3d_pipeline_depth_t r3d_pipeline_depth(R3D_DepthState state, bool write);
r3d_pipeline_stencil_t r3d_pipeline_stencil(R3D_StencilState state);
r3d_pipeline_blend_t r3d_pipeline_blend(R3D_BlendMode mode);
GLenum r3d_pipeline_cull(R3D_CullMode mode);
GLenum r3d_pipeline_shadow_cull(R3D_ShadowCullMode shadowMode, R3D_CullMode cullMode);

#endif // R3D_MODULE_PIPELINE_H
