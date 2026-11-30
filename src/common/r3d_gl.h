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

/* Returns true if the extension is supported, results are cached */
bool r3d_gl_has_extension(const char* name);

/* Returns true if anisotropic filtering is supported, optionally gives the max level */
bool r3d_gl_has_anisotropy(float* max);

/* Discards all pending OpenGL errors */
void r3d_gl_clear_errors(void);

/* Logs and returns true if an OpenGL error is pending */
bool r3d_gl_check_error(const char* msg);

/* GPU timer for debugging, stalls the CPU when stopped */
void r3d_gl_timer_start(const char* label);
double r3d_gl_timer_stop(void);

#endif // R3D_COMMON_GL_H
