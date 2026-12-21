/* r3d_framebuffer.h -- Internal R3D framebuffer module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_FRAMEBUFFER_H
#define R3D_MODULE_FRAMEBUFFER_H

#include <stdbool.h>
#include <glad.h>

// ========================================
// CONSTANTS
// ========================================

#define R3D_FRAMEBUFFER_MAX_COLORS 8

// ========================================
// TYPES
// ========================================

/*
 * What happens to an attachment content when a framebuffer is bound.
 * DONT_CARE behaves like LOAD (OpenGL 4.1 has no invalidation) so it only states the intent.
 */
typedef enum {
    R3D_LOAD_OP_LOAD,
    R3D_LOAD_OP_CLEAR,
    R3D_LOAD_OP_DONT_CARE,
} r3d_load_op_t;

/*
 * 'target' is GL_TEXTURE_2D (or 0), a cube map face (GL_TEXTURE_CUBE_MAP_POSITIVE_X + i),
 * GL_TEXTURE_2D_ARRAY or GL_TEXTURE_CUBE_MAP_ARRAY, 'layer' is only used by the arrays
 * (for cube map arrays it is 'layer * 6 + face').
 */
typedef struct {
    GLuint texture;         //< 0 = no attachment, ends the color list
    GLenum target;
    int level;
    int layer;
    r3d_load_op_t load;
    float clear[4];         //< Clear color, or {depth, stencil} for the depth attachment
} r3d_attachment_t;

/*
 * One framebuffer object is created and cached per combination of attachments.
 * The depth attachment holds stencil too if its format has it.
 */
typedef struct {
    r3d_attachment_t color[R3D_FRAMEBUFFER_MAX_COLORS];
    r3d_attachment_t depth;
    r3d_load_op_t stencilLoad;  //< Separate from the depth load op, clears to depth.clear[1]
    int x, y;                   //< Origin of the render area
    int width, height;          //< Render area, set as viewport
    bool clearArea;             //< Clears only the render area instead of the whole attachments
    bool uncached;              //< One-off configuration (bakes), uses a scratch framebuffer
} r3d_framebuffer_t;

/* Copy between two array textures of the same format and size */
typedef struct {
    GLuint src, dst;
    GLenum target;
    int size;               //< Size of the first level, square
    int levels, layers;     //< Copied from the first ones, six layers per cube map
    bool depth;             //< Depth format
} r3d_framebuffer_copy_t;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_framebuffer_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_framebuffer_quit(void);

/* Binds the framebuffer matching the description, sets the viewport and applies the load ops */
void r3d_framebuffer_bind(const r3d_framebuffer_t* framebuffer);

/* Binds a framebuffer not managed by this module (e.g. the screen) */
void r3d_framebuffer_bind_external(GLuint fbo);

/* Copies the layers of an array texture, to move its content into a larger one */
void r3d_framebuffer_copy_layers(const r3d_framebuffer_copy_t* copy);

/* Destroys the cached framebuffers using this texture, must be called before deleting it */
void r3d_framebuffer_forget_texture(GLuint texture);

/* Saves the framebuffer and viewport set by raylib, nested calls only count the depth */
void r3d_framebuffer_save_state(void);

/* Restores the framebuffer and viewport saved by the outermost r3d_framebuffer_save_state() */
void r3d_framebuffer_restore_state(void);

#endif // R3D_MODULE_FRAMEBUFFER_H
