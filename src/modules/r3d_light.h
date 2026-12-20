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
#include <r3d/r3d_frustum.h>
#include <r3d/r3d_camera.h>
#include <r3d_config.h>
#include <raylib.h>
#include <glad.h>

#include "../common/r3d_array.h"
#include "../common/r3d_gl.h"

// ========================================
// HELPER MACROS
// ========================================

#define R3D_LIGHT_FOR_EACH_SHADOW_JOB(job) \
    R3D_ARRAY_FOR_EACH(R3D_MOD_LIGHT.shadowJobs, r3d_light_shadow_job_t, job)

// ========================================
// TYPES
// ========================================

typedef struct {
    Vector3 center;
    float   radius;
} r3d_light_volume_t;

typedef struct {
    r3d_light_volume_t volume;  // Bounding sphere (spot/omni)
    Matrix viewProj;            // Used for shadow projection (dir/spot)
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
    float shadowSoftness;       // Softness factor for penumbra
    float shadowOpacity;        // Shadow opacity factor
    float shadowDepthBias;      // Constant depth bias
    float shadowSlopeBias;      // Slope-scaled depth bias
    float shadowFar;            // Far plane for shadow projection
    int shadowLayer;            // Shadow map layer index, -1 if no shadow
    R3D_Layer shadowCullMask;   // Layers casting shadows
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

typedef struct {
    R3D_Frustum   frustum;
    Matrix        viewProj;
    Vector3       position;
    float         far;
    R3D_Layer     cullMask;
    R3D_LightType type;
    int           shadowLayer;
    int           layerFace;
} r3d_light_shadow_job_t;

typedef struct {
    Matrix viewProj;            // stored for projection (dir/spot)
    float  far;                 // stored for projection (omni)
    float  tanHalfFov;          // stored for projection (spot), used to scale the PCF radius
    bool   acquired;            // true from acquire until release; drives handle validity checks
    bool   rendered;            // true once shadow content has been rendered at least once since (re)acquired
} r3d_light_shadow_cache_t;

typedef struct {
    GLuint      texture;        // GL_TEXTURE_2D_ARRAY or GL_TEXTURE_CUBE_MAP_ARRAY handle, 0 until first expand
    GLenum      target;         // GL_TEXTURE_2D_ARRAY (dir/spot) or GL_TEXTURE_CUBE_MAP_ARRAY (omni)
    R3D_ARRAY(int) freeList;    // currently free layer indices
    R3D_ARRAY(r3d_light_shadow_cache_t) cache; // indexed by layer
    uint32_t    layerCount;     // total number of allocated layers (GL side)
    int         size;           // shadow map resolution
    int         growth;         // number of layers added per expand
} r3d_light_shadow_array_t;

// ========================================
// MODULE STATE
// ========================================

extern struct r3d_light {
    r3d_light_shadow_array_t shadowArrays[R3D_LIGHT_TYPE_COUNT];
    R3D_ARRAY(r3d_light_shadow_job_t) shadowJobs;
    r3d_light_data_array_t lights;  // in GPU order after r3d_light_upload()
    r3d_light_data_array_t sorted;  // scratch used to sort the lights
    R3D_ARRAY(float) gpuData;       // content of the light buffer
    r3d_light_counts_t counts;
    r3d_gl_stream_texture_t data;   // Light data (RGBA32F texels)
    int maxTexels;                  // GL_MAX_TEXTURE_BUFFER_SIZE
} R3D_MOD_LIGHT;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_light_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_light_quit(void);

/* Adds a light to the frame, and the jobs of its shadow map if it must be rendered */
void r3d_light_push(const R3D_Light* light, const R3D_ShadowMap* map, bool updateShadow);

/* Removes all the lights and shadow jobs of the frame */
void r3d_light_clear(void);

/* Sorts the lights in GPU order and uploads the light buffer, see r3d_light_counts_t */
void r3d_light_upload(void);

/*
 * Replaces the shadow jobs by the ones of the directional lights, fitted around a point instead
 * of the camera, then uploads the lights again. Returns false if there is nothing to render.
 */
bool r3d_light_fit_dir_shadows(Vector3 center);

/* Returns a light by its GPU index, valid after r3d_light_upload() */
const r3d_light_data_t* r3d_light_get(int index);

/* Returns the buffer texture of the light data (RGBA32F) */
GLuint r3d_light_texture(void);

/**/
const char* r3d_light_type_name(R3D_LightType type);

/**/
int r3d_light_acquire_shadow_layer(R3D_LightType type);

/**/
void r3d_light_release_shadow_layer(R3D_LightType type, int layer);

/* Binds and clears a shadow map layer (and face for omni lights) as framebuffer */
void r3d_light_bind_shadow_map(R3D_LightType type, int layer, int face);

/* Returns if the shadow map layer is valid */
bool r3d_light_shadow_layer_is_valid(R3D_LightType type, int layer);

/* Get the shadow map dimensions */
int r3d_light_shadow_map_size(R3D_LightType type);

/* Get a shadow map array texture ID */
GLuint r3d_light_shadow_map(R3D_LightType type);

/**/
r3d_light_shadow_cache_t* r3d_light_shadow_cache(R3D_LightType type, int layer);

// ========================================
// INLINE QUERIES
// ========================================

static inline const r3d_light_counts_t* r3d_light_counts(void)
{
    return &R3D_MOD_LIGHT.counts;
}

static inline bool r3d_light_has_shadow_job(void)
{
    return R3D_MOD_LIGHT.shadowJobs.count > 0;
}

#endif // R3D_MODULE_LIGHT_H
