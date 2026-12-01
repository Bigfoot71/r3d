/* r3d_array.h -- Common R3D typed growable arrays.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_COMMON_ARRAY_H
#define R3D_COMMON_ARRAY_H

#include "./r3d_helper.h"

// ========================================
// ARRAY MACROS
// ========================================

/* Growable array of 'T', empty when zero-initialized */
#define R3D_ARRAY(T) struct { T* data; size_t count, capacity; }

/* Ensures room for 'extra' more elements */
#define R3D_ARRAY_RESERVE(a, extra) \
    r3d_array_reserve((void**)&(a).data, &(a).capacity, (a).count + (size_t)(extra), sizeof(*(a).data))

/* Appends 'value' */
#define R3D_ARRAY_PUSH(a, value) \
    (R3D_ARRAY_RESERVE(a, 1), (a).data[(a).count++] = (value))

/* Releases the memory, the array stays usable */
#define R3D_ARRAY_FREE(a) \
    (r3d_free((a).data), (a).data = NULL, (a).count = (a).capacity = 0)

// ========================================
// INLINED FUNCTIONS
// ========================================

static inline void r3d_array_reserve(void** data, size_t* capacity, size_t needed, size_t elemSize)
{
    if (needed <= *capacity) return;
    size_t newCapacity = R3D_MAX(needed, *capacity * 2);
    *data = r3d_realloc(*data, newCapacity * elemSize);
    *capacity = newCapacity;
}

#endif // R3D_COMMON_ARRAY_H
