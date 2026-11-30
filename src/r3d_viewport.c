/* r3d_viewport.c -- R3D Viewport Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_viewport.h>
#include <r3d_config.h>
#include <glad.h>

#include "./common/r3d_helper.h"
#include "./modules/r3d_target.h"
#include "./r3d_core_state.h"

// ========================================
// INTERNAL FUNCTIONS
// ========================================

void r3d_viewport_unload_all(void)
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

R3D_Viewport* R3D_LoadViewport(int capacityWidth, int capacityHeight)
{
    if (capacityWidth <= 0 || capacityHeight <= 0)
    {
        R3D_TRACELOG(LOG_ERROR, "Invalid viewport capacity (%dx%d)", capacityWidth, capacityHeight);
        return NULL;
    }

    GLint maxTexSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);

    // Capacity is rounded up to a multiple of 16 by the target set
    maxTexSize &= ~15;
    capacityWidth = R3D_MIN(capacityWidth, maxTexSize);
    capacityHeight = R3D_MIN(capacityHeight, maxTexSize);

    R3D_Viewport* viewport = r3d_zalloc(sizeof(*viewport));
    viewport->settings = R3D_VIEWPORT_SETTINGS_BASE;
    viewport->targets = r3d_target_create_set(capacityWidth, capacityHeight);

    viewport->next = R3D.viewports;
    R3D.viewports = viewport;

    return viewport;
}

void R3D_UnloadViewport(R3D_Viewport* viewport)
{
    if (viewport == NULL || viewport == R3D.defaultViewport) return;

    if (viewport == R3D.viewport)
    {
        R3D_TRACELOG(LOG_ERROR, "Cannot unload a viewport while rendering with it");
        return;
    }

    R3D_Viewport** link = &R3D.viewports;
    while (*link != NULL && *link != viewport) link = &(*link)->next;
    if (*link == NULL) return;

    *link = viewport->next;

    r3d_target_destroy_set(viewport->targets);
    r3d_free(viewport);
}

void R3D_GetViewportCapacity(const R3D_Viewport* viewport, int* width, int* height)
{
    viewport = R3D_VIEWPORT(viewport);
    if (width) *width = viewport->targets->capW;
    if (height) *height = viewport->targets->capH;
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
}

float R3D_GetRenderScale(const R3D_Viewport* viewport)
{
    return R3D_VIEWPORT(viewport)->settings.renderScale;
}

void R3D_SetRenderScale(R3D_Viewport* viewport, float scale)
{
    R3D_VIEWPORT(viewport)->settings.renderScale = scale;
}

void R3D_GetRenderSize(const R3D_Viewport* viewport, int* width, int* height)
{
    viewport = R3D_VIEWPORT(viewport);
    if (width) *width = viewport->settings.renderWidth;
    if (height) *height = viewport->settings.renderHeight;
}

void R3D_SetRenderSize(R3D_Viewport* viewport, int width, int height)
{
    viewport = R3D_VIEWPORT(viewport);
    viewport->settings.renderWidth = R3D_MAX(width, 0);
    viewport->settings.renderHeight = R3D_MAX(height, 0);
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
