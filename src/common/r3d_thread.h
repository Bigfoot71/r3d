/* r3d_thread.h -- Common R3D Threading Header
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_COMMON_THREAD_H
#define R3D_COMMON_THREAD_H

// Avoids conflicts between windows.h and raylib
#ifdef _WIN32
#   define NOGDI
#   define NOUSER
#   define WIN32_LEAN_AND_MEAN
#   include <windows.h>
#   undef near
#   undef far
#endif

#if defined(R3D_NO_C11_THREADS)
#   include <stdlib.h>        // Before tinycthread, whose call_once() macro conflicts with C23
#   include <tinycthread.h>
#else
#   include <threads.h>
#endif

#endif // R3D_COMMON_THREAD_H
