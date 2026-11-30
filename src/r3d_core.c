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

#include "./modules/r3d_texture.h"
#include "./modules/r3d_target.h"
#include "./modules/r3d_shader.h"
#include "./modules/r3d_driver.h"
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
    [R3D_HINT_FORWARD_LIGHT_PER_MESH]        = 16,
    [R3D_HINT_PROBE_ILLUMINATION_MAX_ACTIVE] = 32,
    [R3D_HINT_PROBE_REFLECTION_MAX_ACTIVE]   = 8,
    [R3D_HINT_SHADOW_DIR_SIZE]               = 4096,
    [R3D_HINT_SHADOW_SPOT_SIZE]              = 2048,
    [R3D_HINT_SHADOW_OMNI_SIZE]              = 2048,
    [R3D_HINT_IBL_IRRADIANCE_SIZE]           = 32,
    [R3D_HINT_IBL_PREFILTER_SIZE]            = 128,
    [R3D_HINT_DEFAULT_VIEWPORT_WIDTH]        = 0,
    [R3D_HINT_DEFAULT_VIEWPORT_HEIGHT]       = 0,
};

// ========================================
// SHARED CORE STATE
// ========================================

struct r3d_core_state R3D = {0};

// ========================================
// INTERNAL FUNCTIONS
// ========================================

/*
 * Size of the largest monitor in framebuffer pixels, never smaller than the current framebuffer.
 * Monitor sizes are in screen coordinates, hence the DPI scale (HiDPI / Retina).
 */
static void get_default_viewport_capacity(int* width, int* height)
{
    Vector2 dpi = GetWindowScaleDPI();
    int w = GetRenderWidth();
    int h = GetRenderHeight();

    for (int i = 0; i < GetMonitorCount(); i++)
    {
        w = R3D_MAX(w, (int)(GetMonitorWidth(i) * dpi.x + 0.5f));
        h = R3D_MAX(h, (int)(GetMonitorHeight(i) * dpi.y + 0.5f));
    }

    if (w <= 0 || h <= 0)
    {
        w = 1920;
        h = 1080;
    }

    if (R3D_HINT(R3D_HINT_DEFAULT_VIEWPORT_WIDTH) > 0) w = R3D_HINT(R3D_HINT_DEFAULT_VIEWPORT_WIDTH);
    if (R3D_HINT(R3D_HINT_DEFAULT_VIEWPORT_HEIGHT) > 0) h = R3D_HINT(R3D_HINT_DEFAULT_VIEWPORT_HEIGHT);

    *width = w;
    *height = h;
}

/*
 * Destroys every loaded viewport, including the default one.
 */
static void unload_all_viewports(void)
{
    R3D_Viewport* viewport = R3D.viewports;
    while (viewport != NULL)
    {
        R3D_Viewport* next = viewport->next;
        r3d_target_destroy_set(viewport->targets);
        r3d_free(viewport);
        viewport = next;
    }

    R3D.viewports = NULL;
    R3D.defaultViewport = NULL;
}

// ========================================
// PUBLIC API
// ========================================

void R3D_SetHint(R3D_Hint hint, int value)
{
    if (R3D.initialized || hint < 0 || hint >= R3D_HINT_COUNT) return;

    const int MIN_BUFFER_SZ   = 8;
    const int MIN_DRAW_CALLS  = 1;
    const int MIN_FREE_SLOTS  = 1;
    const int MIN_TEXMAP_SIZE = 2;

    static bool maxTexSizeFetched = false;
    static GLint maxTexSize = 1024;

    if (!maxTexSizeFetched)
    {
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
        maxTexSizeFetched = true;
    }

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
    case R3D_HINT_FORWARD_LIGHT_PER_MESH:
        value = R3D_CLAMP(value, 1, R3D_SHADER_LIGHT_FORWARD_UBO_CAP);
        break;
    case R3D_HINT_PROBE_ILLUMINATION_MAX_ACTIVE:
        value = R3D_CLAMP(value, 1, R3D_SHADER_PROBE_ILLUMINATION_UBO_CAP);
        break;
    case R3D_HINT_PROBE_REFLECTION_MAX_ACTIVE:
        value = R3D_CLAMP(value, 1, R3D_SHADER_PROBE_REFLECTION_UBO_CAP);
        break;
    case R3D_HINT_SHADOW_DIR_SIZE:
        value = R3D_CLAMP(value, MIN_TEXMAP_SIZE, maxTexSize);
        break;
    case R3D_HINT_SHADOW_SPOT_SIZE:
        value = R3D_CLAMP(value, MIN_TEXMAP_SIZE, maxTexSize);
        break;
    case R3D_HINT_SHADOW_OMNI_SIZE:
        value = R3D_CLAMP(value, MIN_TEXMAP_SIZE, maxTexSize);
        break;
    case R3D_HINT_IBL_IRRADIANCE_SIZE:
        value = R3D_CLAMP(value, MIN_TEXMAP_SIZE, maxTexSize);
        break;
    case R3D_HINT_IBL_PREFILTER_SIZE:
        value = R3D_CLAMP(value, MIN_TEXMAP_SIZE, maxTexSize);
        break;
    case R3D_HINT_DEFAULT_VIEWPORT_WIDTH:
    case R3D_HINT_DEFAULT_VIEWPORT_HEIGHT:
        value = R3D_CLAMP(value, 0, maxTexSize);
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

    R3D.environment = R3D_ENVIRONMENT_BASE;
    R3D.material    = R3D_MATERIAL_BASE;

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

    if (!r3d_target_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init target module");
        return false;
    }

    if (!r3d_shader_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init shader module");
        return false;
    }

    if (!r3d_driver_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init driver module");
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

    if (!r3d_env_init())
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to init env module");
        return false;
    }

    int capW = 0, capH = 0;
    get_default_viewport_capacity(&capW, &capH);

    R3D.defaultViewport = R3D_LoadViewport(capW, capH);
    if (R3D.defaultViewport == NULL)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to create default viewport");
        return false;
    }

    R3D.initialized = true;

    R3D_GetViewportCapacity(NULL, &capW, &capH);
    R3D_TRACELOG(LOG_INFO, "Initialized successfully (default viewport: %dx%d)", capW, capH);

    return true;
}

void R3D_Close(void)
{
    unload_all_viewports();
    r3d_stack_destroy(R3D.stack);
    r3d_texture_quit();
    r3d_target_quit();
    r3d_shader_quit();
    r3d_driver_quit();
    r3d_render_quit();
    r3d_light_quit();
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
