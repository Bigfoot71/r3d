/* r3d_light.c -- Internal R3D light module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_light.h"

#include <r3d/r3d_frustum.h>
#include <r3d_config.h>
#include <raymath.h>
#include <stdint.h>
#include <string.h>
#include <float.h>

#include "../common/r3d_helper.h"
#include "../common/r3d_math.h"
#include "./r3d_framebuffer.h"
#include "../r3d_core_state.h"

// ========================================
// CONSTANTS
// ========================================

#define SHADOW_DIR_LAYER_GROWTH     2
#define SHADOW_SPOT_LAYER_GROWTH    4
#define SHADOW_OMNI_LAYER_GROWTH    4

#define LIGHT_TEXELS                4   //< Texels per light in the light buffer
#define SHADOW_TEXELS               2   //< Texels of shadow parameters
#define SHADOW_MATRIX_TEXELS        4   //< Texels of the shadow matrix (dir/spot only)

// ========================================
// MODULE STATE
// ========================================

struct r3d_light R3D_MOD_LIGHT;

// ========================================
// SHADOW ARRAY FUNCTIONS
// ========================================

static void shadow_array_allocate_texture(GLuint texture, GLenum target, int size, uint32_t layers)
{
    int actualLayers = (target == GL_TEXTURE_CUBE_MAP_ARRAY) ? (int)layers * 6 : (int)layers;

    glBindTexture(target, texture);
    glTexImage3D(
        target, 0, GL_DEPTH_COMPONENT16, size, size, actualLayers,
        0, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, NULL
    );

    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    if (target == GL_TEXTURE_CUBE_MAP_ARRAY)
    {
        glTexParameteri(target, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    }

    glTexParameteri(target, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(target, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);

    glBindTexture(target, 0);
}

static r3d_light_shadow_array_t shadow_array_create(GLenum target, int size, int growth)
{
    r3d_light_shadow_array_t arr = {0};

    arr.target   = target;
    arr.size     = size;
    arr.growth   = growth;

    return arr;
}

static void shadow_array_destroy(r3d_light_shadow_array_t* arr)
{
    if (arr->texture != 0)
    {
        r3d_framebuffer_forget_texture(arr->texture);
        glDeleteTextures(1, &arr->texture);
    }

    R3D_ARRAY_FREE(arr->cache);
    R3D_ARRAY_FREE(arr->freeList);

    *arr = (r3d_light_shadow_array_t){0};
}

static bool shadow_array_expand(r3d_light_shadow_array_t* arr, uint32_t growth)
{
    uint32_t newLayerCount = arr->layerCount + growth;

    GLuint newTexture;
    glGenTextures(1, &newTexture);
    shadow_array_allocate_texture(newTexture, arr->target, arr->size, newLayerCount);

    // Copy existing content into the new texture if any
    if (arr->layerCount > 0 && arr->texture != 0)
    {
        r3d_framebuffer_save_state();

        int facesPerLayer = (arr->target == GL_TEXTURE_CUBE_MAP_ARRAY) ? 6 : 1;
        int layerFaces = (int)arr->layerCount * facesPerLayer;

        for (int layerFace = 0; layerFace < layerFaces; layerFace++)
        {
            r3d_framebuffer_bind(&(r3d_framebuffer_t) {
                .depth = {.texture = arr->texture, .target = arr->target, .layer = layerFace},
                .width = arr->size, .height = arr->size,
                .uncached = true,
            });
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(arr->target, newTexture);
            glCopyTexSubImage3D(arr->target, 0, 0, 0, layerFace, 0, 0, arr->size, arr->size);
        }

        glBindTexture(arr->target, 0);
        r3d_framebuffer_restore_state();
    }

    if (arr->texture != 0)
    {
        r3d_framebuffer_forget_texture(arr->texture);
        glDeleteTextures(1, &arr->texture);
    }
    arr->texture = newTexture;

    // Resize the cache (new entries zero-initialized => valid = false)
    R3D_ARRAY_RESIZE(arr->cache, newLayerCount);

    // Newly allocated layers become available
    for (uint32_t layer = arr->layerCount; layer < newLayerCount; layer++)
    {
        R3D_ARRAY_PUSH(arr->freeList, (int)layer);
    }

    arr->layerCount = newLayerCount;

    return true;
}

static int shadow_array_acquire_layer(r3d_light_shadow_array_t* arr)
{
    if (arr->freeList.count == 0)
    {
        if (!shadow_array_expand(arr, (uint32_t)arr->growth))
        {
            return -1;
        }
    }

    int layer = R3D_ARRAY_POP(arr->freeList);

    r3d_light_shadow_cache_t* cache = &arr->cache.data[layer];
    cache->acquired = true;
    cache->rendered = false;

    return layer;
}

static void shadow_array_release_layer(r3d_light_shadow_array_t* arr, int layer)
{
    r3d_light_shadow_cache_t* cache = &arr->cache.data[layer];
    cache->acquired = false;
    cache->rendered = false;

    R3D_ARRAY_PUSH(arr->freeList, layer);
}

// ========================================
// LIGHT FUNCTIONS
// ========================================

/* Bounding sphere of what the camera sees within the range of the light */
static r3d_light_volume_t light_dir_camera_volume(float range, R3D_Camera camera, double aspect)
{
    float camNear   = range / 1000.0f;
    float camFar    = range;
    float camFovy   = (float)camera.fovy;
    float camAspect = (float)aspect;

    float farH      = camFar * tanf(camFovy * (DEG2RAD * 0.5f));
    float halfDepth = (camFar - camNear) * 0.5f;
    float radius    = sqrtf(farH * farH * (1.0f + camAspect * camAspect) + halfDepth * halfDepth);

    Vector3 forward       = R3D_GetCameraForward(camera);
    Vector3 frustumCenter = Vector3Add(camera.position, Vector3Scale(forward, (camNear + camFar) * 0.5f));

    return (r3d_light_volume_t) {.center = frustumCenter, .radius = radius};
}

static Matrix light_dir_view_proj(Vector3 dir, r3d_light_volume_t volume)
{
    Vector3 center = volume.center;
    float radius = volume.radius;

    float ax = fabsf(dir.x);
    float ay = fabsf(dir.y);
    float az = fabsf(dir.z);

    Vector3 up         = (ax <= ay && ax <= az) ? (Vector3){1,0,0} : (ay <= az) ? (Vector3){0,1,0} : (Vector3){0,0,1};
    Vector3 lightRight = Vector3Normalize(Vector3CrossProduct(up, dir));
    Vector3 lightUp    = Vector3CrossProduct(dir, lightRight);

    float texelSize = (radius * 2.0f) / (float)R3D_HINT(R3D_HINT_SHADOW_DIR_SIZE);
    float cx = floorf(Vector3DotProduct(center, lightRight) / texelSize) * texelSize;
    float cy = floorf(Vector3DotProduct(center, lightUp) / texelSize) * texelSize;
    float cz = Vector3DotProduct(center, dir);

    Vector3 snappedCenter = Vector3Add(
        Vector3Add(
            Vector3Scale(lightRight, cx),
            Vector3Scale(lightUp, cy)
        ),
        Vector3Scale(dir, cz)
    );

    const float zExtension = 100.0f; // Extent to capture objects behind the camera
    Vector3 eye = Vector3Subtract(snappedCenter, Vector3Scale(dir, radius + zExtension));
    Matrix view = MatrixLookAt(eye, snappedCenter, lightUp);

    float near = 0.0f;
    float far  = zExtension + radius * 2.0f;

    Matrix proj = MatrixOrtho(-radius, radius, -radius, radius, near, far);

    return MatrixMultiply(view, proj);
}

static Matrix light_spot_view_proj(Vector3 pos, Vector3 dir, float range, float outerDeg, float softness, int size, float* outTanHalf)
{
    const float MIN_HALF_ANGLE = 1.0f;
    const float MAX_HALF_ANGLE = 80.0f;

    float near = 0.05f;
    float far  = range;

    float halfAngle = Clamp(outerDeg, MIN_HALF_ANGLE, MAX_HALF_ANGLE) * DEG2RAD;
    float fsize = (float)R3D_MAX(size, 4); // avoids a null denominator for tiny maps (yeah)
    float s = R3D_MAX(softness, 0.0f) / fsize;
    float tanHalf = (tanf(halfAngle) + 2.0f * s) / (1.0f - 2.0f / fsize);

    Vector3 up  = {0, 1, 0};
    float upDot = fabsf(Vector3DotProduct(dir, up));
    if (upDot > 0.99f) up = (Vector3){1, 0, 0};

    Matrix view = MatrixLookAt(pos, Vector3Add(pos, dir), up);
    Matrix proj = MatrixPerspective(2.0f * atanf(tanHalf), 1.0, near, far);

    *outTanHalf = tanHalf;

    return MatrixMultiply(view, proj);
}

static void light_omni_view_proj(Vector3 pos, float range, Matrix* outMatrices, float* outFar)
{
    static const Vector3 DIRS[6] = {
        {  1.0,  0.0,  0.0 }, { -1.0,  0.0,  0.0 },
        {  0.0,  1.0,  0.0 }, {  0.0, -1.0,  0.0 },
        {  0.0,  0.0,  1.0 }, {  0.0,  0.0, -1.0 }
    };

    static const Vector3 UPS[6] = {
        {  0.0, -1.0,  0.0 }, {  0.0, -1.0,  0.0 },
        {  0.0,  0.0,  1.0 }, {  0.0,  0.0, -1.0 },
        {  0.0, -1.0,  0.0 }, {  0.0, -1.0,  0.0 }
    };

    float near = 0.05f;
    float far  = range;

    Matrix proj = MatrixPerspective(90 * DEG2RAD, 1.0, near, far);

    for (int face = 0; face < 6; face++)
    {
        Vector3 target = Vector3Add(pos, DIRS[face]);
        Matrix view = MatrixLookAt(pos, target, UPS[face]);
        outMatrices[face] = MatrixMultiply(view, proj);
    }

    *outFar = far;
}

static r3d_light_volume_t light_spot_volume(Vector3 pos, Vector3 dir, float range, float outerCos)
{
    r3d_light_volume_t volume = {0};

    float tanTheta2 = (1.0f - outerCos * outerCos) / (outerCos * outerCos);

    if (outerCos >= 0.70710678f)
    {
        volume.radius = range * (1.0f + tanTheta2) * 0.5f;
        volume.center = Vector3Add(pos, Vector3Scale(dir, volume.radius));
    }
    else
    {
        volume.radius = range * sqrtf(tanTheta2);
        volume.center = Vector3Add(pos, Vector3Scale(dir, range));
    }

    return volume;
}

static void light_dir_push(const R3D_Light* light, const R3D_ShadowMap* map, R3D_Camera camera, double aspect, bool updateShadow)
{
    r3d_light_data_t data = {
        .volume      = {.center = {0}, .radius = FLT_MAX},
        .color       = r3d_color_srgb_to_linear_vec3(light->color),
        .direction   = Vector3Normalize(light->direction),
        .energy      = light->energy,
        .specular    = light->specular,
        .range       = light->range,
        .fogEnergy   = light->fogEnergy,
        .type        = light->type,
        .shadowLayer = -1,
    };

    if (map && light->range > 0.0f)
    {
        int mapLayer = (int)map->handle - 1;

        r3d_light_shadow_cache_t* cache = r3d_light_shadow_cache(map->type, mapLayer);

        if (R3D.viewport == NULL)
        {
            // No camera to fit, done around each probe by r3d_light_fit_dir_shadows()
            cache->rendered = false;
        }
        else if (!cache->rendered || updateShadow)
        {
            cache->viewProj = light_dir_view_proj(data.direction, light_dir_camera_volume(data.range, camera, aspect));
            cache->rendered = true; // Assume it will be rendered in advance

            r3d_light_shadow_job_t job = {
                .frustum     = R3D_ComputeFrustum(cache->viewProj),
                .viewProj    = cache->viewProj,
                .cullMask    = map->cullMask,
                .type        = light->type,
                .shadowLayer = mapLayer,
            };

            R3D_ARRAY_PUSH(R3D_MOD_LIGHT.shadowJobs, job);
        }

        data.viewProj        = cache->viewProj;
        data.shadowSoftness  = map->softness / (float)R3D_HINT(R3D_HINT_SHADOW_DIR_SIZE);
        data.shadowOpacity   = map->opacity;
        data.shadowDepthBias = map->depthBias;
        data.shadowSlopeBias = map->slopeBias;
        data.shadowFar       = cache->far;
        data.shadowLayer     = mapLayer;
        data.shadowCullMask  = map->cullMask;
    }

    R3D_ARRAY_PUSH(R3D_MOD_LIGHT.lights, data);
}

static void light_spot_push(const R3D_Light* light, const R3D_ShadowMap* map, bool updateShadow)
{
    float range = light->range;
    if (range <= 0.0f) return;

    Vector3 position  = light->position;
    Vector3 direction = Vector3Normalize(light->direction);
    float outerCutOff = cosf(light->outerCutOff * DEG2RAD);
    r3d_light_volume_t volume = light_spot_volume(position, direction, range, outerCutOff);

    r3d_light_shadow_cache_t* cache = NULL;
    bool mustRenderShadow = false;
    int  mapLayer = -1;

    if (map)
    {
        mapLayer = (int)map->handle - 1;
        cache = r3d_light_shadow_cache(map->type, mapLayer);
        mustRenderShadow = !cache->rendered || updateShadow;
    }

    if (mustRenderShadow)
    {
        cache->viewProj = light_spot_view_proj(
            position, direction, range, light->outerCutOff,
            map->softness, R3D_HINT(R3D_HINT_SHADOW_SPOT_SIZE),
            &cache->tanHalfFov
        );
        cache->rendered = true; // Assume it will be rendered in advance

        r3d_light_shadow_job_t job = {
            .frustum     = R3D_ComputeFrustum(cache->viewProj),
            .viewProj    = cache->viewProj,
            .cullMask    = map->cullMask,
            .type        = light->type,
            .shadowLayer = mapLayer,
        };

        R3D_ARRAY_PUSH(R3D_MOD_LIGHT.shadowJobs, job);
    }

    r3d_light_data_t data = {
        .volume      = volume,
        .color       = r3d_color_srgb_to_linear_vec3(light->color),
        .position    = position,
        .direction   = direction,
        .energy      = light->energy,
        .specular    = light->specular,
        .range       = range,
        .falloff     = R3D_MAX(light->falloff, 1e-4f),
        .innerCutOff = cosf(light->innerCutOff * DEG2RAD),
        .outerCutOff = outerCutOff,
        .fogEnergy   = light->fogEnergy,
        .type        = light->type,
    };

    if (map)
    {
        data.viewProj        = cache->viewProj;
        data.shadowSoftness  = map->softness / cache->tanHalfFov / (float)R3D_HINT(R3D_HINT_SHADOW_SPOT_SIZE);
        data.shadowOpacity   = map->opacity;
        data.shadowDepthBias = map->depthBias;
        data.shadowSlopeBias = map->slopeBias;
        data.shadowFar       = cache->far;
        data.shadowLayer     = mapLayer;
    }
    else
    {
        data.shadowLayer = -1;
    }

    R3D_ARRAY_PUSH(R3D_MOD_LIGHT.lights, data);
}

static void light_omni_push(const R3D_Light* light, const R3D_ShadowMap* map, bool updateShadow)
{
    if (light->range <= 0.0f) return;

    r3d_light_shadow_cache_t* cache = NULL;
    bool mustRenderShadow = false;
    int  mapLayer = -1;

    if (map)
    {
        mapLayer = (int)map->handle - 1;
        cache = r3d_light_shadow_cache(map->type, mapLayer);
        mustRenderShadow = !cache->rendered || updateShadow;
    }

    if (mustRenderShadow)
    {
        cache->rendered = true; // Assume it will be rendered in advance

        Matrix viewProjs[6];
        light_omni_view_proj(light->position, light->range, viewProjs, &cache->far);

        for (int i = 0; i < 6; i++)
        {
            r3d_light_shadow_job_t job = {
                .frustum     = R3D_ComputeFrustum(viewProjs[i]),
                .viewProj    = viewProjs[i],
                .position    = light->position,
                .far         = cache->far,
                .cullMask    = map->cullMask,
                .type        = light->type,
                .shadowLayer = mapLayer,
                .layerFace   = i,
            };

            R3D_ARRAY_PUSH(R3D_MOD_LIGHT.shadowJobs, job);
        }
    }

    r3d_light_data_t data = {
        .volume      = {.center = light->position, .radius = light->range},
        .color       = r3d_color_srgb_to_linear_vec3(light->color),
        .position    = light->position,
        .energy      = light->energy,
        .specular    = light->specular,
        .range       = light->range,
        .falloff     = R3D_MAX(light->falloff, 1e-4f),
        .fogEnergy   = light->fogEnergy,
        .type        = light->type,
    };

    if (map)
    {
        data.shadowSoftness  = map->softness / (float)R3D_HINT(R3D_HINT_SHADOW_OMNI_SIZE);
        data.shadowOpacity   = map->opacity;
        data.shadowDepthBias = map->depthBias;
        data.shadowSlopeBias = map->slopeBias;
        data.shadowFar       = cache->far;
        data.shadowLayer     = mapLayer;
    }
    else
    {
        data.shadowLayer = -1;
    }

    R3D_ARRAY_PUSH(R3D_MOD_LIGHT.lights, data);
}

/* Group of a light in the GPU order, see r3d_light_counts_t */
static int light_gpu_group(const r3d_light_data_t* light)
{
    bool shadowed = (light->shadowLayer >= 0 && light->shadowOpacity != 0.0f);
    return ((light->type != R3D_LIGHT_DIR) ? 2 : 0) + (shadowed ? 1 : 0);
}

/* Returns the floats of a texel range of the light buffer, grown if needed */
static float* light_gpu_texels(int texel, int count)
{
    size_t length = (size_t)(texel + count) * 4;
    if (R3D_MOD_LIGHT.gpuData.count < length)
    {
        R3D_ARRAY_RESIZE(R3D_MOD_LIGHT.gpuData, length);
    }
    return &R3D_MOD_LIGHT.gpuData.data[texel * 4];
}

static void light_gpu_write_matrix_rows(float* t, const Matrix* m)
{
    const float rows[16] = {
        m->m0, m->m4, m->m8,  m->m12,
        m->m1, m->m5, m->m9,  m->m13,
        m->m2, m->m6, m->m10, m->m14,
        m->m3, m->m7, m->m11, m->m15,
    };
    memcpy(t, rows, sizeof(rows));
}

/*
 * Light texels:
 *   0: position.xyz, range
 *   1: direction.xyz, falloff
 *   2: color * energy, specular
 *   3: cone scale, cone offset, fog energy, shadow texel (-1 if none)
 * Shadow texels, after all the lights:
 *   0: softness, opacity, depth bias, slope bias
 *   1: far, layer, type, unused
 *   2-5: view projection rows (dir/spot only)
 */
static void light_gpu_write(int index, const r3d_light_data_t* light, bool shadowed, int* shadowTexel)
{
    // Spot cone factor as 'theta * scale + offset', omni lights always get 1
    float coneScale = 0.0f, coneOffset = 1.0f;
    if (light->type == R3D_LIGHT_SPOT)
    {
        coneScale = 1.0f / R3D_MAX(light->innerCutOff - light->outerCutOff, 1e-4f);
        coneOffset = -light->outerCutOff * coneScale;
    }

    int shadow = -1;
    if (shadowed)
    {
        shadow = *shadowTexel;

        bool hasMatrix = (light->type != R3D_LIGHT_OMNI);
        int count = SHADOW_TEXELS + (hasMatrix ? SHADOW_MATRIX_TEXELS : 0);
        float* t = light_gpu_texels(shadow, count);

        const float params[8] = {
            light->shadowSoftness, light->shadowOpacity, light->shadowDepthBias, light->shadowSlopeBias,
            light->shadowFar, (float)light->shadowLayer, (float)light->type, 0.0f,
        };
        memcpy(t, params, sizeof(params));
        if (hasMatrix) light_gpu_write_matrix_rows(t + 8, &light->viewProj);

        *shadowTexel += count;
    }

    const float texels[16] = {
        light->position.x, light->position.y, light->position.z, light->range,
        light->direction.x, light->direction.y, light->direction.z, light->falloff,
        light->color.x * light->energy, light->color.y * light->energy, light->color.z * light->energy, light->specular,
        coneScale, coneOffset, light->fogEnergy, (float)shadow,
    };
    memcpy(light_gpu_texels(index * LIGHT_TEXELS, LIGHT_TEXELS), texels, sizeof(texels));
}

/* Fills and uploads the light buffer, the lights must be in GPU order */
static void light_gpu_upload(void)
{
    R3D_MOD_LIGHT.gpuData.count = 0;

    int count = R3D_MOD_LIGHT.counts.dir + R3D_MOD_LIGHT.counts.local;
    int shadowTexel = count * LIGHT_TEXELS;

    for (int i = 0; i < count; i++)
    {
        const r3d_light_data_t* light = &R3D_MOD_LIGHT.lights.data[i];
        light_gpu_write(i, light, (light_gpu_group(light) & 1) != 0, &shadowTexel);
    }

    r3d_gl_stream_texture_upload(&R3D_MOD_LIGHT.data, R3D_MOD_LIGHT.gpuData.data, R3D_MOD_LIGHT.gpuData.count * sizeof(float));
}

static bool light_check_shadow_validity(const R3D_Light* light, const R3D_ShadowMap* map)
{
    bool valid = true;

    if (!r3d_light_shadow_layer_is_valid(map->type, (int)map->handle - 1))
    {
        const char* mType = r3d_light_type_name(map->type);
        R3D_TRACELOG(LOG_WARNING, "Invalid pushed shadow map (type: %s | handle: %d)", mType, map->handle);

        valid = false;
    }
    else if (map->type != light->type)
    {
        const char* mType = r3d_light_type_name(map->type);
        const char* lType = r3d_light_type_name(light->type);
        R3D_TRACELOG(LOG_WARNING, "Incompatible pushed shadow map (type: %s) with given light (type: %s)", mType, lType);

        valid = false;
    }

    return valid;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_light_init(void)
{
    memset(&R3D_MOD_LIGHT, 0, sizeof(R3D_MOD_LIGHT));

    R3D_MOD_LIGHT.shadowArrays[R3D_LIGHT_DIR]  = shadow_array_create(GL_TEXTURE_2D_ARRAY, R3D_HINT(R3D_HINT_SHADOW_DIR_SIZE), SHADOW_DIR_LAYER_GROWTH);
    R3D_MOD_LIGHT.shadowArrays[R3D_LIGHT_SPOT] = shadow_array_create(GL_TEXTURE_2D_ARRAY, R3D_HINT(R3D_HINT_SHADOW_SPOT_SIZE), SHADOW_SPOT_LAYER_GROWTH);
    R3D_MOD_LIGHT.shadowArrays[R3D_LIGHT_OMNI] = shadow_array_create(GL_TEXTURE_CUBE_MAP_ARRAY, R3D_HINT(R3D_HINT_SHADOW_OMNI_SIZE), SHADOW_OMNI_LAYER_GROWTH);

    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &R3D_MOD_LIGHT.maxTexels);

    r3d_gl_stream_texture_create(&R3D_MOD_LIGHT.data, GL_RGBA32F);

    return true;
}

void r3d_light_quit(void)
{
    for (int i = 0; i < R3D_LIGHT_TYPE_COUNT; i++)
    {
        shadow_array_destroy(&R3D_MOD_LIGHT.shadowArrays[i]);
    }

    R3D_ARRAY_FREE(R3D_MOD_LIGHT.shadowJobs);
    R3D_ARRAY_FREE(R3D_MOD_LIGHT.lights);
    R3D_ARRAY_FREE(R3D_MOD_LIGHT.sorted);
    R3D_ARRAY_FREE(R3D_MOD_LIGHT.gpuData);

    r3d_gl_stream_texture_destroy(&R3D_MOD_LIGHT.data);
}

void r3d_light_push(const R3D_Light* light, const R3D_ShadowMap* map, bool updateShadow)
{
    if (map && !light_check_shadow_validity(light, map))
    {
        map = NULL;
    }

    switch (light->type)
    {
    case R3D_LIGHT_DIR:
        light_dir_push(light, map, R3D.viewState.camera, R3D.viewState.aspect, updateShadow);
        break;

    case R3D_LIGHT_SPOT:
        light_spot_push(light, map, updateShadow);
        break;

    case R3D_LIGHT_OMNI:
        light_omni_push(light, map, updateShadow);
        break;

    default:
        break;
    }
}

void r3d_light_clear(void)
{
    R3D_MOD_LIGHT.shadowJobs.count = 0;
    R3D_MOD_LIGHT.lights.count = 0;
    R3D_MOD_LIGHT.counts = (r3d_light_counts_t) {0};
}

void r3d_light_upload(void)
{
    int count = (int)R3D_MOD_LIGHT.lights.count;

    // Every light needs its texels, shadows are the worst case
    int maxLights = R3D_MOD_LIGHT.maxTexels / (LIGHT_TEXELS + SHADOW_TEXELS + SHADOW_MATRIX_TEXELS);
    if (count > maxLights)
    {
        R3D_TRACELOG(LOG_WARNING, "Too many lights (%d), only %d are rendered", count, maxLights);
        count = maxLights;
    }

    /* --- Stable sort by GPU group --- */

    int groupSize[4] = {0};
    for (int i = 0; i < count; i++)
    {
        groupSize[light_gpu_group(&R3D_MOD_LIGHT.lights.data[i])]++;
    }

    int groupStart[4] = {0};
    for (int g = 1; g < 4; g++) groupStart[g] = groupStart[g - 1] + groupSize[g - 1];

    R3D_ARRAY_RESERVE(R3D_MOD_LIGHT.sorted, count);
    R3D_MOD_LIGHT.sorted.count = count;
    for (int i = 0; i < count; i++)
    {
        const r3d_light_data_t* light = &R3D_MOD_LIGHT.lights.data[i];
        R3D_MOD_LIGHT.sorted.data[groupStart[light_gpu_group(light)]++] = *light;
    }

    r3d_light_data_array_t unsorted = R3D_MOD_LIGHT.lights;
    R3D_MOD_LIGHT.lights = R3D_MOD_LIGHT.sorted;
    R3D_MOD_LIGHT.sorted = unsorted;

    r3d_light_counts_t* counts = &R3D_MOD_LIGHT.counts;
    counts->dir = groupSize[0] + groupSize[1];
    counts->dirShadowed = groupSize[1];
    counts->local = groupSize[2] + groupSize[3];
    counts->localShadowed = groupSize[3];
    counts->fog = false;

    for (int i = 0; i < count; i++)
    {
        counts->fog |= (R3D_MOD_LIGHT.lights.data[i].fogEnergy != 0.0f);
    }

    light_gpu_upload();
}

bool r3d_light_fit_dir_shadows(Vector3 center)
{
    const r3d_light_counts_t* counts = &R3D_MOD_LIGHT.counts;

    R3D_MOD_LIGHT.shadowJobs.count = 0;
    if (counts->dirShadowed == 0) return false;

    for (int i = counts->dir - counts->dirShadowed; i < counts->dir; i++)
    {
        r3d_light_data_t* light = &R3D_MOD_LIGHT.lights.data[i];
        light->viewProj = light_dir_view_proj(light->direction, (r3d_light_volume_t) {center, light->range});

        r3d_light_shadow_job_t job = {
            .frustum     = R3D_ComputeFrustum(light->viewProj),
            .viewProj    = light->viewProj,
            .cullMask    = light->shadowCullMask,
            .type        = light->type,
            .shadowLayer = light->shadowLayer,
        };

        R3D_ARRAY_PUSH(R3D_MOD_LIGHT.shadowJobs, job);
    }

    light_gpu_upload();

    return true;
}

const r3d_light_data_t* r3d_light_get(int index)
{
    return &R3D_MOD_LIGHT.lights.data[index];
}

GLuint r3d_light_texture(void)
{
    return R3D_MOD_LIGHT.data.texture;
}

const char* r3d_light_type_name(R3D_LightType type)
{
    switch (type)
    {
    case R3D_LIGHT_DIR:  return "Directional";
    case R3D_LIGHT_SPOT: return "Spot";
    case R3D_LIGHT_OMNI: return "Omni";
    default: break;
    }
    return NULL;
}

int r3d_light_acquire_shadow_layer(R3D_LightType type)
{
    return shadow_array_acquire_layer(&R3D_MOD_LIGHT.shadowArrays[type]);
}

void r3d_light_release_shadow_layer(R3D_LightType type, int layer)
{
    if (r3d_light_shadow_layer_is_valid(type, layer))
    {
        shadow_array_release_layer(&R3D_MOD_LIGHT.shadowArrays[type], layer);
    }
}

void r3d_light_bind_shadow_map(R3D_LightType type, int layer, int face)
{
    R3D_ASSERT((type == R3D_LIGHT_OMNI && face >= 0 && face < 6) || (type != R3D_LIGHT_OMNI && face == 0));

    r3d_light_shadow_array_t* arr = &R3D_MOD_LIGHT.shadowArrays[type];
    int stride = (type == R3D_LIGHT_OMNI) ? 6 : 1;

    r3d_framebuffer_bind(&(r3d_framebuffer_t) {
        .depth = {
            .texture = arr->texture,
            .target = arr->target,
            .layer = layer * stride + face,
            .load = R3D_LOAD_OP_CLEAR,
            .clear = {1.0f},
        },
        .width = arr->size, .height = arr->size,
    });
}

bool r3d_light_shadow_layer_is_valid(R3D_LightType type, int layer)
{
    r3d_light_shadow_array_t* arr = &R3D_MOD_LIGHT.shadowArrays[type];

    if (layer < 0 || (uint32_t)layer >= arr->layerCount)
    {
        return false;
    }

    return arr->cache.data[layer].acquired;
}

int r3d_light_shadow_map_size(R3D_LightType type)
{
    return R3D_MOD_LIGHT.shadowArrays[type].size;
}

GLuint r3d_light_shadow_map(R3D_LightType type)
{
    return R3D_MOD_LIGHT.shadowArrays[type].texture;
}

r3d_light_shadow_cache_t* r3d_light_shadow_cache(R3D_LightType type, int layer)
{
    R3D_ASSERT(layer >= 0);
    return &R3D_MOD_LIGHT.shadowArrays[type].cache.data[layer];
}
