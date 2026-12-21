/* r3d_light.h -- Internal R3D light module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_LIGHT_H
#define R3D_MODULE_LIGHT_H

#include <r3d/r3d_lighting.h>
#include <r3d_config.h>
#include <raylib.h>
#include <glad.h>

#include "../common/r3d_array.h"
#include "../common/r3d_gl.h"

// ========================================
// TYPES
// ========================================

typedef struct {
    Vector3 center;
    float   radius;
} r3d_light_volume_t;

typedef struct {
    r3d_light_volume_t volume;  // Bounding sphere (spot/omni)
    Vector3 color;
    Vector3 position;           // Light position (spot/omni)
    Vector3 direction;          // Light direction (dir/spot)
    float energy;
    float specular;
    float range;                // Maximum distance (spot/omni)
    float falloff;              // Distance falloff factor (spot/omni)
    float innerCutOff;          // Spot light inner cutoff angle
    float outerCutOff;          // Spot light outer cutoff angle
    float fogEnergy;            // Volumetric fog energy multiplier
    int shadow;                 // Entry of the shadow module, -1 if no shadow
    R3D_LightType type;
} r3d_light_data_t;

typedef R3D_ARRAY(r3d_light_data_t) r3d_light_data_array_t;

/*
 * Light counts in GPU order: directional, then local (spot and omni),
 * each grouped by shadow state. Local lights are culled per cluster.
 */
typedef struct {
    int dir;                    // Directional lights, they come first
    int dirShadowed;            // Directional lights with shadow, at the end of the directional ones
    int local;                  // Local lights, after the directional ones
    int localShadowed;          // Local lights with shadow, at the end of the local ones
    bool fog;                   // At least one light contributes to the volumetric fog
} r3d_light_counts_t;

// ========================================
// MODULE STATE
// ========================================

extern struct r3d_light {
    r3d_light_data_array_t lights;  // in GPU order after r3d_light_prepare()
    r3d_light_data_array_t sorted;  // scratch used to sort the lights
    r3d_light_counts_t counts;
} R3D_MOD_LIGHT;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_light_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_light_quit(void);

/* Adds a light to the frame, with its shadow map if any */
void r3d_light_push(const R3D_Light* light, const R3D_ShadowMap* map, bool updateShadow);

/* Removes all the lights of the frame */
void r3d_light_clear(void);

/* Sorts the lights in GPU order and writes them at the start of the cluster data, see r3d_light_counts_t */
void r3d_light_prepare(void);

/* Writes the lights again, after a change of their shadows */
void r3d_light_write(void);

/* Returns a light by its GPU index, valid after r3d_light_prepare() */
const r3d_light_data_t* r3d_light_get(int index);

/**/
const char* r3d_light_type_name(R3D_LightType type);

// ========================================
// INLINE QUERIES
// ========================================

static inline const r3d_light_counts_t* r3d_light_counts(void)
{
    return &R3D_MOD_LIGHT.counts;
}

#endif // R3D_MODULE_LIGHT_H
