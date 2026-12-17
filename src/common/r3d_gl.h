/* r3d_gl.h -- Common R3D OpenGL utilities.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_COMMON_GL_H
#define R3D_COMMON_GL_H

#include <stdbool.h>
#include <stddef.h>
#include <glad.h>

// ========================================
// EXTENSIONS
// ========================================

/* Returns true if the extension is supported, results are cached */
bool r3d_gl_has_extension(const char* name);

/* Returns true if anisotropic filtering is supported, optionally gives the max level */
bool r3d_gl_has_anisotropy(float* max);

// ========================================
// ERRORS
// ========================================

/* Discards all pending OpenGL errors */
void r3d_gl_clear_errors(void);

/* Logs and returns true if an OpenGL error is pending */
bool r3d_gl_check_error(const char* msg);

// ========================================
// STREAM TEXTURES
// ========================================

/*
 * Buffer texture rewritten every frame, its storage only grows, by powers of two,
 * so each upload orphans a storage of the same size that the driver can recycle.
 */
typedef struct {
    GLuint buffer;
    GLuint texture;
    size_t capacity;
} r3d_gl_stream_texture_t;

/* Creates the buffer and its texture with the given texel format */
void r3d_gl_stream_texture_create(r3d_gl_stream_texture_t* st, GLenum format);

/* Deletes the buffer and its texture */
void r3d_gl_stream_texture_destroy(r3d_gl_stream_texture_t* st);

/* Replaces the content, does nothing if 'size' is zero since nothing will read it */
void r3d_gl_stream_texture_upload(r3d_gl_stream_texture_t* st, const void* data, size_t size);

// ========================================
// TIMER
// ========================================

/* GPU timer for debugging, stalls the CPU when stopped */
void r3d_gl_timer_start(const char* label);
double r3d_gl_timer_stop(void);

#endif // R3D_COMMON_GL_H
