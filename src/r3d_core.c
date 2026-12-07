/* r3d_core.h -- R3D Core Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_viewport.h>
#include <r3d/r3d_core.h>
#include <raymath.h>
#include <float.h>
#include <glad.h>

#include "./common/r3d_helper.h"
#include "./common/r3d_math.h"

#include "./modules/r3d_framebuffer.h"
#include "./modules/r3d_viewport.h"
#include "./modules/r3d_pipeline.h"
#include "./modules/r3d_geometry.h"
#include "./modules/r3d_texture.h"
#include "./modules/r3d_cluster.h"
#include "./modules/r3d_shader.h"
#include "./modules/r3d_render.h"
#include "./modules/r3d_light.h"
#include "./modules/r3d_env.h"

#include "./r3d_core_state.h"

// ========================================
// CONSTANTS
// ========================================

static const int R3D_HINT_DEFAULTS[R3D_HINT_COUNT] = {
    [R3D_HINT_MESH_VERTEX_BUFFER_CAPACITY]   = 65536,
    [R3D_HINT_MESH_INDEX_BUFFER_CAPACITY]    = 131072,
    [R3D_HINT_MESH_STREAMING_CAPACITY]       = 128,
    [R3D_HINT_DRAW_CALL_CAPACITY]            = 1024,
    [R3D_HINT_PROBE_ILLUMINATION_MAX_ACTIVE] = 32,
    [R3D_HINT_PROBE_REFLECTION_MAX_ACTIVE]   = 8,
    [R3D_HINT_SHADOW_DIR_SIZE]               = 4096,
    [R3D_HINT_SHADOW_SPOT_SIZE]              = 2048,
    [R3D_HINT_SHADOW_OMNI_SIZE]              = 2048,
    [R3D_HINT_IBL_IRRADIANCE_SIZE]           = 32,
    [R3D_HINT_IBL_PREFILTER_SIZE]            = 128,
    [R3D_HINT_IBL_IRRADIANCE_QUALITY]        = 16,
    [R3D_HINT_IBL_PREFILTER_SAMPLES]         = 64,
    [R3D_HINT_DEFAULT_VIEWPORT_WIDTH]        = 0,
    [R3D_HINT_DEFAULT_VIEWPORT_HEIGHT]       = 0,
};

// ========================================
// SHARED CORE STATE
// ========================================

struct r3d_core_state R3D = {0};

// ========================================
// PUBLIC API
// ========================================

void R3D_SetHint(R3D_Hint hint, int value)
{
    if (R3D.initialized || hint < 0 || hint >= R3D_HINT_COUNT) return;

    // No GL call here, hints can be set before the window exists.
    // Texture sizes are limited to the GPU maximum in R3D_Init()

    const int MIN_BUFFER_SZ   = 8;
    const int MIN_DRAW_CALLS  = 1;
    const int MIN_FREE_SLOTS  = 1;
    const int MIN_TEXMAP_SIZE = 2;

    switch (hint)
    {
    case R3D_HINT_MESH_VERTEX_BUFFER_CAPACITY:
        value = R3D_MAX(value, MIN_BUFFER_SZ);
        break;
    case R3D_HINT_MESH_INDEX_BUFFER_CAPACITY:
        value = R3D_MAX(value, MIN_BUFFER_SZ);
        break;
    case R3D_HINT_MESH_STREAMING_CAPACITY:
        value = R3D_MAX(value, MIN_FREE_SLOTS);
        break;
    case R3D_HINT_DRAW_CALL_CAPACITY:
        value = R3D_MAX(value, MIN_DRAW_CALLS);
        break;
    case R3D_HINT_PROBE_ILLUMINATION_MAX_ACTIVE:
        value = R3D_CLAMP(value, 1, R3D_SHADER_PROBE_ILLUMINATION_UBO_CAP);
        break;
    case R3D_HINT_PROBE_REFLECTION_MAX_ACTIVE:
        value = R3D_CLAMP(value, 1, R3D_SHADER_PROBE_REFLECTION_UBO_CAP);
        break;
    case R3D_HINT_SHADOW_DIR_SIZE:
        value = R3D_MAX(value, MIN_TEXMAP_SIZE);
        break;
    case R3D_HINT_SHADOW_SPOT_SIZE:
        value = R3D_MAX(value, MIN_TEXMAP_SIZE);
        break;
    case R3D_HINT_SHADOW_OMNI_SIZE:
        value = R3D_MAX(value, MIN_TEXMAP_SIZE);
        break;
    case R3D_HINT_IBL_IRRADIANCE_SIZE:
        value = R3D_MAX(value, MIN_TEXMAP_SIZE);
        break;
    case R3D_HINT_IBL_PREFILTER_SIZE:
        value = R3D_MAX(value, MIN_TEXMAP_SIZE);
        break;
    case R3D_HINT_IBL_IRRADIANCE_QUALITY:
        value = R3D_MAX(value, 1);
        break;
    case R3D_HINT_IBL_PREFILTER_SAMPLES:
        value = R3D_CLAMP(value, 1, 4096);
        break;
    case R3D_HINT_DEFAULT_VIEWPORT_WIDTH:
    case R3D_HINT_DEFAULT_VIEWPORT_HEIGHT:
        value = R3D_MAX(value, 0);
        break;
    case R3D_HINT_COUNT:
        break;
    }

    R3D.hints[hint] = (r3d_hint_t) {
        .value = value, .override = true,
    };
}

int R3D_GetHint(R3D_Hint hint)
{
    if (hint < 0 || hint >= R3D_HINT_COUNT) return 0;
    r3d_hint_t h = R3D.hints[hint];

    if (!R3D.initialized && !h.override)
    {
        return R3D_HINT_DEFAULTS[hint];
    }
    return h.value;
}

bool R3D_Init(void)
{
    R3D.matCubeViews[0] = MatrixLookAt((Vector3) {0}, (Vector3) { 1.0f,  0.0f,  0.0f}, (Vector3) {0.0f, -1.0f,  0.0f});
    R3D.matCubeViews[1] = MatrixLookAt((Vector3) {0}, (Vector3) {-1.0f,  0.0f,  0.0f}, (Vector3) {0.0f, -1.0f,  0.0f});
    R3D.matCubeViews[2] = MatrixLookAt((Vector3) {0}, (Vector3) { 0.0f,  1.0f,  0.0f}, (Vector3) {0.0f,  0.0f,  1.0f});
    R3D.matCubeViews[3] = MatrixLookAt((Vector3) {0}, (Vector3) { 0.0f, -1.0f,  0.0f}, (Vector3) {0.0f,  0.0f, -1.0f});
    R3D.matCubeViews[4] = MatrixLookAt((Vector3) {0}, (Vector3) { 0.0f,  0.0f,  1.0f}, (Vector3) {0.0f, -1.0f,  0.0f});
    R3D.matCubeViews[5] = MatrixLookAt((Vector3) {0}, (Vector3) { 0.0f,  0.0f, -1.0f}, (Vector3) {0.0f, -1.0f,  0.0f});

    R3D.material = R3D_MATERIAL_BASE;

    R3D.viewState.camera   = R3D_CAMERA_BASE;
    R3D.viewState.view     = R3D_MATRIX_IDENTITY;
    R3D.viewState.invView  = R3D_MATRIX_IDENTITY;
    R3D.viewState.proj     = R3D_MATRIX_IDENTITY;
    R3D.viewState.invProj  = R3D_MATRIX_IDENTITY;
    R3D.viewState.viewProj = R3D_MATRIX_IDENTITY;
    R3D.viewState.aspect   = 1.0;

    R3D.textureFilter = TEXTURE_FILTER_TRILINEAR;
    R3D.textureWrap   = TEXTURE_WRAP_CLAMP;

    for (int i = 0; i < R3D_HINT_COUNT; i++)
    {
        if (!R3D.hints[i].override)
        {
            R3D.hints[i].value = R3D_HINT_DEFAULTS[i];
        }
    }

    // Texture sizes set by hints are limited to what the GPU supports
    GLint maxTexSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);

    static const R3D_Hint textureHints[] = {
        R3D_HINT_SHADOW_DIR_SIZE, R3D_HINT_SHADOW_SPOT_SIZE, R3D_HINT_SHADOW_OMNI_SIZE,
        R3D_HINT_IBL_IRRADIANCE_SIZE, R3D_HINT_IBL_PREFILTER_SIZE,
        R3D_HINT_DEFAULT_VIEWPORT_WIDTH, R3D_HINT_DEFAULT_VIEWPORT_HEIGHT,
    };

    for (int i = 0; i < (int)(sizeof(textureHints) / sizeof(textureHints[0])); i++)
    {
        int* value = &R3D.hints[textureHints[i]].value;
        *value = R3D_MIN(*value, (int)maxTexSize);
    }

    R3D.stack = r3d_stack_create(1024 * 1024);
    if (R3D.stack == NULL)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to create internal stack allocator");
        return false;
    }

    if (!r3d_texture_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init texture module");
        return false;
    }

    if (!r3d_framebuffer_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init framebuffer module");
        return false;
    }

    if (!r3d_shader_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init shader module");
        return false;
    }

    if (!r3d_pipeline_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init pipeline module");
        return false;
    }

    if (!r3d_geometry_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init geometry module");
        return false;
    }

    if (!r3d_render_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init render module");
        return false;
    }

    if (!r3d_light_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init light module");
        return false;
    }

    if (!r3d_cluster_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init cluster module");
        return false;
    }

    if (!r3d_env_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init env module");
        return false;
    }

    if (!r3d_viewport_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init viewport module");
        return false;
    }

    R3D.initialized = true;

    int capW = 0, capH = 0;
    R3D_GetViewportCapacity(NULL, &capW, &capH);
    R3D_TRACELOG(LOG_INFO, "Initialized successfully (default viewport: %dx%d)", capW, capH);

    return true;
}

void R3D_Close(void)
{
    r3d_viewport_quit();
    r3d_stack_destroy(R3D.stack);
    r3d_texture_quit();
    r3d_framebuffer_quit();
    r3d_shader_quit();
    r3d_pipeline_quit();
    r3d_render_quit();
    r3d_geometry_quit();
    r3d_light_quit();
    r3d_cluster_quit();
    r3d_env_quit();

    memset(&R3D, 0, sizeof(R3D));
}

void R3D_SetTextureFilter(TextureFilter filter)
{
    R3D.textureFilter = filter;
}

void R3D_SetTextureWrap(TextureWrap wrap)
{
    R3D.textureWrap = wrap;
}
