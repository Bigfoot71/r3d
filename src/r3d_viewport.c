/* r3d_viewport.c -- R3D Viewport Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_viewport.h>
#include <r3d_config.h>

#include "./modules/r3d_viewport.h"
#include "./common/r3d_helper.h"
#include "./r3d_core_state.h"

// ========================================
// INTERNAL FUNCTIONS
// ========================================

/* A render size is either 0x0 (follow the output rectangle) or strictly positive */
static bool is_valid_render_size(int width, int height)
{
    return (width == 0 && height == 0) || (width > 0 && height > 0);
}

// ========================================
// PUBLIC API
// ========================================

R3D_Viewport* R3D_LoadViewport(int capacityWidth, int capacityHeight)
{
    if (capacityWidth <= 0 || capacityHeight <= 0)
    {
        R3D_TRACELOG(LOG_ERROR, "Invalid viewport capacity (%dx%d)", capacityWidth, capacityHeight);
        return NULL;
    }

    return r3d_viewport_create(capacityWidth, capacityHeight);
}

void R3D_UnloadViewport(R3D_Viewport* viewport)
{
    if (viewport == NULL || viewport == R3D_MOD_VIEWPORT.defaultViewport) return;

    if (viewport == R3D.viewport)
    {
        R3D_TRACELOG(LOG_ERROR, "Cannot unload a viewport while rendering with it");
        return;
    }

    r3d_viewport_destroy(viewport);
}

void R3D_GetViewportCapacity(const R3D_Viewport* viewport, int* width, int* height)
{
    viewport = R3D_VIEWPORT(viewport);
    if (width) *width = viewport->capacityWidth;
    if (height) *height = viewport->capacityHeight;
}

R3D_ViewportSettings* R3D_GetViewportSettings(R3D_Viewport* viewport)
{
    return &R3D_VIEWPORT(viewport)->settings;
}

void R3D_SetViewportSettings(R3D_Viewport* viewport, const R3D_ViewportSettings* settings)
{
    if (settings == NULL) return;

    viewport = R3D_VIEWPORT(viewport);
    viewport->settings = *settings;
    viewport->settings.antiAliasingPreset = R3D_CLAMP(settings->antiAliasingPreset, 0, R3D_ANTI_ALIASING_PRESET_COUNT - 1);

    if (!is_valid_render_size(settings->renderWidth, settings->renderHeight))
    {
        R3D_TRACELOG(LOG_ERROR, "Invalid render size (%dx%d), the output rectangle size will be used", settings->renderWidth, settings->renderHeight);
        viewport->settings.renderWidth = 0;
        viewport->settings.renderHeight = 0;
    }
}

void R3D_GetRenderSize(const R3D_Viewport* viewport, int* width, int* height)
{
    viewport = R3D_VIEWPORT(viewport);
    if (width) *width = viewport->settings.renderWidth;
    if (height) *height = viewport->settings.renderHeight;
}

void R3D_SetRenderSize(R3D_Viewport* viewport, int width, int height)
{
    if (!is_valid_render_size(width, height))
    {
        R3D_TRACELOG(LOG_ERROR, "Invalid render size (%dx%d), expected both sizes greater than zero, or 0x0", width, height);
        return;
    }

    viewport = R3D_VIEWPORT(viewport);
    viewport->settings.renderWidth = width;
    viewport->settings.renderHeight = height;
}

R3D_AntiAliasingMode R3D_GetAntiAliasingMode(const R3D_Viewport* viewport)
{
    return R3D_VIEWPORT(viewport)->settings.antiAliasingMode;
}

void R3D_SetAntiAliasingMode(R3D_Viewport* viewport, R3D_AntiAliasingMode mode)
{
    R3D_VIEWPORT(viewport)->settings.antiAliasingMode = mode;
}

R3D_AntiAliasingPreset R3D_GetAntiAliasingPreset(const R3D_Viewport* viewport)
{
    return R3D_VIEWPORT(viewport)->settings.antiAliasingPreset;
}

void R3D_SetAntiAliasingPreset(R3D_Viewport* viewport, R3D_AntiAliasingPreset preset)
{
    R3D_VIEWPORT(viewport)->settings.antiAliasingPreset = R3D_CLAMP(preset, 0, R3D_ANTI_ALIASING_PRESET_COUNT - 1);
}

R3D_AspectMode R3D_GetAspectMode(const R3D_Viewport* viewport)
{
    return R3D_VIEWPORT(viewport)->settings.aspectMode;
}

void R3D_SetAspectMode(R3D_Viewport* viewport, R3D_AspectMode mode)
{
    R3D_VIEWPORT(viewport)->settings.aspectMode = mode;
}

R3D_UpscaleMode R3D_GetUpscaleMode(const R3D_Viewport* viewport)
{
    return R3D_VIEWPORT(viewport)->settings.upscaleMode;
}

void R3D_SetUpscaleMode(R3D_Viewport* viewport, R3D_UpscaleMode mode)
{
    R3D_VIEWPORT(viewport)->settings.upscaleMode = mode;
}

R3D_DownscaleMode R3D_GetDownscaleMode(const R3D_Viewport* viewport)
{
    return R3D_VIEWPORT(viewport)->settings.downscaleMode;
}

void R3D_SetDownscaleMode(R3D_Viewport* viewport, R3D_DownscaleMode mode)
{
    R3D_VIEWPORT(viewport)->settings.downscaleMode = mode;
}

R3D_OutputMode R3D_GetOutputMode(const R3D_Viewport* viewport)
{
    return R3D_VIEWPORT(viewport)->settings.outputMode;
}

void R3D_SetOutputMode(R3D_Viewport* viewport, R3D_OutputMode mode)
{
    R3D_VIEWPORT(viewport)->settings.outputMode = mode;
}

bool R3D_IsVelocityEnabled(const R3D_Viewport* viewport)
{
    return R3D_VIEWPORT(viewport)->settings.velocity;
}

void R3D_SetVelocityEnabled(R3D_Viewport* viewport, bool enabled)
{
    R3D_VIEWPORT(viewport)->settings.velocity = enabled;
}
