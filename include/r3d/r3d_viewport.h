/* r3d_viewport.h -- R3D Viewport Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_VIEWPORT_H
#define R3D_VIEWPORT_H

#include "./r3d_platform.h"
#include <stddef.h>

/**
 * @defgroup Viewport
 * @brief Independent rendering contexts.
 *
 * A viewport owns everything specific to a rendering like
 * its render targets, its history and its presentation settings.
 *
 * Its targets are allocated once at a fixed capacity. Each frame only renders
 * into the part of them matching the render size, which is derived from the
 * output rectangle given to @ref R3D_BeginPro().
 *
 * A default viewport is created by @ref R3D_Init(). Every function taking a
 * viewport accepts NULL to refer to it. Create additional viewports when
 * rendering several independent views in the same frame (split-screen, etc).
 *
 * ## Usage
 *
 * ```c
 * R3D_Viewport* viewport = R3D_LoadViewport(1920, 1080);
 * R3D_SetRenderScale(viewport, 0.5f);
 *
 * R3D_BeginPro(viewport, camera, (RenderTexture) {0}, (Rectangle) {0});
 *     // ...
 * R3D_End();
 *
 * R3D_UnloadViewport(viewport);
 * ```
 *
 * @{
 */

// ========================================
// ENUM TYPES
// ========================================

/**
 * @brief Anti-aliasing modes used during rendering.
 *
 * Anti-aliasing reduces visible jagged edges (aliasing artifacts)
 * in the final rendered image.
 */
typedef enum R3D_AntiAliasingMode {
    R3D_ANTI_ALIASING_MODE_NONE,  ///< No anti-aliasing. Best performance, visible jagged edges.
    R3D_ANTI_ALIASING_MODE_FXAA,  ///< Fast Approximate AA. Smooths edges efficiently but may appear blurry.
    R3D_ANTI_ALIASING_MODE_SMAA,  ///< Subpixel Morphological AA. Sharper than FXAA, moderate performance cost.
} R3D_AntiAliasingMode;

/**
 * @brief Quality presets for anti-aliasing.
 *
 * Presets adjust internal algorithm parameters (e.g. edge detection,
 * search steps, thresholds). Higher presets increase quality and GPU cost.
 */
typedef enum R3D_AntiAliasingPreset {
    R3D_ANTI_ALIASING_PRESET_LOW,     ///< Performance-oriented preset with reduced quality.
    R3D_ANTI_ALIASING_PRESET_MEDIUM,  ///< Balanced quality/performance preset.
    R3D_ANTI_ALIASING_PRESET_HIGH,    ///< High quality preset with increased GPU cost.
    R3D_ANTI_ALIASING_PRESET_ULTRA,   ///< Maximum quality preset, highest performance cost.
    R3D_ANTI_ALIASING_PRESET_COUNT,   ///< Number of presets (not a valid preset value).
} R3D_AntiAliasingPreset;

/**
 * @brief Aspect ratio handling modes for rendering.
 */
typedef enum R3D_AspectMode {
    R3D_ASPECT_EXPAND,      ///< Stretches the fixed render size to fill the output rectangle.
    R3D_ASPECT_KEEP         ///< Preserves the fixed render size aspect ratio, adding empty gaps if necessary.
} R3D_AspectMode;

/**
 * @brief Upscaling/filtering methods for rendering output.
 *
 * Applied when the output rectangle is larger than the render size.
 */
typedef enum R3D_UpscaleMode {
    R3D_UPSCALE_NEAREST,    ///< Nearest-neighbor upscaling: very fast, but produces blocky pixels.
    R3D_UPSCALE_LINEAR,     ///< Bilinear upscaling: very fast, smoother than nearest, but can appear blurry.
    R3D_UPSCALE_BICUBIC,    ///< Bicubic upscaling: slower, smoother, and less blurry than linear.
    R3D_UPSCALE_LANCZOS     ///< Lanczos-2 upscaling: preserves more fine details, but is the most expensive.
} R3D_UpscaleMode;

/**
 * @brief Downscaling/filtering methods for rendering output.
 *
 * Applied when the output rectangle is smaller than the render size.
 */
typedef enum R3D_DownscaleMode {
    R3D_DOWNSCALE_NEAREST,  ///< Nearest-neighbor downscaling: very fast, but produces aliasing.
    R3D_DOWNSCALE_LINEAR,   ///< Bilinear filtering. Fast, may show moire on high-frequency content.
    R3D_DOWNSCALE_RGSS,     ///< 4-sample supersampling. Reduces aliasing and moire, low cost. Recommended default.
    R3D_DOWNSCALE_PDSS      ///< 16-sample supersampling. Better color accuracy than RGSS, higher cost.
} R3D_DownscaleMode;

/**
 * @brief Defines the buffer presented by R3D_End().
 * @note Nothing will be output if the requested target has not been created / used.
 */
typedef enum R3D_OutputMode {
    R3D_OUTPUT_SCENE,
    R3D_OUTPUT_ALBEDO,
    R3D_OUTPUT_NORMAL,
    R3D_OUTPUT_ORM,
    R3D_OUTPUT_RADIANCE,
    R3D_OUTPUT_SPECULAR,
    R3D_OUTPUT_SSAO,
    R3D_OUTPUT_SSIL,
    R3D_OUTPUT_SSGI,
    R3D_OUTPUT_SSR,
    R3D_OUTPUT_BLOOM,
    R3D_OUTPUT_DOF,
} R3D_OutputMode;

// ========================================
// STRUCT TYPES
// ========================================

/**
 * @brief Opaque viewport handle.
 */
typedef struct R3D_Viewport R3D_Viewport;

/**
 * @brief Presentation settings of a viewport.
 *
 * The render size is either relative to the output rectangle (renderScale),
 * or fixed when renderWidth and renderHeight are both greater than zero.
 * It is always limited to the viewport capacity.
 */
typedef struct R3D_ViewportSettings {
    float renderScale;                          ///< Render size relative to the output rectangle (default: 1.0f)
    int renderWidth;                            ///< Fixed render width, 0 to use renderScale (default: 0)
    int renderHeight;                           ///< Fixed render height, 0 to use renderScale (default: 0)
    R3D_AspectMode aspectMode;                  ///< Aspect handling, only used with a fixed render size (default: EXPAND)
    R3D_UpscaleMode upscaleMode;                ///< Filter used when the render size is smaller than the output (default: NEAREST)
    R3D_DownscaleMode downscaleMode;            ///< Filter used when the render size is larger than the output (default: NEAREST)
    R3D_AntiAliasingMode antiAliasingMode;      ///< Anti-aliasing mode (default: NONE)
    R3D_AntiAliasingPreset antiAliasingPreset;  ///< Anti-aliasing quality preset (default: MEDIUM)
    R3D_OutputMode outputMode;                  ///< Buffer presented by R3D_End() (default: SCENE)
} R3D_ViewportSettings;

// ========================================
// DEFAULTS
// ========================================

#define R3D_VIEWPORT_SETTINGS_BASE                             \
    R3D_LITERAL(R3D_ViewportSettings) {                        \
        .renderScale        = 1.0f,                            \
        .renderWidth        = 0,                               \
        .renderHeight       = 0,                               \
        .aspectMode         = R3D_ASPECT_EXPAND,               \
        .upscaleMode        = R3D_UPSCALE_NEAREST,             \
        .downscaleMode      = R3D_DOWNSCALE_NEAREST,           \
        .antiAliasingMode   = R3D_ANTI_ALIASING_MODE_NONE,     \
        .antiAliasingPreset = R3D_ANTI_ALIASING_PRESET_MEDIUM, \
        .outputMode         = R3D_OUTPUT_SCENE,                \
    }

// ========================================
// PUBLIC API
// ========================================

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Creates a viewport with the given capacity.
 *
 * The capacity is the maximum render size, it cannot be changed afterwards.
 * It may be slightly rounded up internally. Targets are allocated on first use.
 *
 * @return The new viewport, or NULL on failure.
 */
R3DAPI R3D_Viewport* R3D_LoadViewport(int capacityWidth, int capacityHeight);

/**
 * @brief Destroys a viewport and its render targets.
 *
 * Must not be called between R3D_Begin*() and R3D_End().
 * NULL (the default viewport) is ignored.
 */
R3DAPI void R3D_UnloadViewport(R3D_Viewport* viewport);

/**
 * @brief Gets the capacity of a viewport, in pixels.
 */
R3DAPI void R3D_GetViewportCapacity(const R3D_Viewport* viewport, int* width, int* height);

/**
 * @brief Gets a pointer to the settings of a viewport.
 *
 * Modifications take effect on the next R3D_End().
 */
R3DAPI R3D_ViewportSettings* R3D_GetViewportSettings(R3D_Viewport* viewport);

/**
 * @brief Replaces all the settings of a viewport.
 */
R3DAPI void R3D_SetViewportSettings(R3D_Viewport* viewport, const R3D_ViewportSettings* settings);

/**
 * @brief Gets the render scale, relative to the output rectangle.
 */
R3DAPI float R3D_GetRenderScale(const R3D_Viewport* viewport);

/**
 * @brief Sets the render scale, relative to the output rectangle (e.g. 0.5 or 2.0).
 *
 * Only used while no fixed render size is set.
 */
R3DAPI void R3D_SetRenderScale(R3D_Viewport* viewport, float scale);

/**
 * @brief Gets the fixed render size, zero if the render scale is used.
 */
R3DAPI void R3D_GetRenderSize(const R3D_Viewport* viewport, int* width, int* height);

/**
 * @brief Sets a fixed render size, or zero to use the render scale again.
 */
R3DAPI void R3D_SetRenderSize(R3D_Viewport* viewport, int width, int height);

/**
 * @brief Gets the anti-aliasing mode.
 */
R3DAPI R3D_AntiAliasingMode R3D_GetAntiAliasingMode(const R3D_Viewport* viewport);

/**
 * @brief Sets the anti-aliasing mode.
 */
R3DAPI void R3D_SetAntiAliasingMode(R3D_Viewport* viewport, R3D_AntiAliasingMode mode);

/**
 * @brief Gets the anti-aliasing quality preset.
 */
R3DAPI R3D_AntiAliasingPreset R3D_GetAntiAliasingPreset(const R3D_Viewport* viewport);

/**
 * @brief Sets the anti-aliasing quality preset.
 *
 * Changing the preset may trigger a shader compilation the first time.
 */
R3DAPI void R3D_SetAntiAliasingPreset(R3D_Viewport* viewport, R3D_AntiAliasingPreset preset);

/**
 * @brief Gets the aspect mode.
 */
R3DAPI R3D_AspectMode R3D_GetAspectMode(const R3D_Viewport* viewport);

/**
 * @brief Sets the aspect mode, only used with a fixed render size.
 */
R3DAPI void R3D_SetAspectMode(R3D_Viewport* viewport, R3D_AspectMode mode);

/**
 * @brief Gets the upscaling filter.
 */
R3DAPI R3D_UpscaleMode R3D_GetUpscaleMode(const R3D_Viewport* viewport);

/**
 * @brief Sets the upscaling filter.
 */
R3DAPI void R3D_SetUpscaleMode(R3D_Viewport* viewport, R3D_UpscaleMode mode);

/**
 * @brief Gets the downscaling filter.
 */
R3DAPI R3D_DownscaleMode R3D_GetDownscaleMode(const R3D_Viewport* viewport);

/**
 * @brief Sets the downscaling filter.
 */
R3DAPI void R3D_SetDownscaleMode(R3D_Viewport* viewport, R3D_DownscaleMode mode);

/**
 * @brief Gets the output mode.
 */
R3DAPI R3D_OutputMode R3D_GetOutputMode(const R3D_Viewport* viewport);

/**
 * @brief Sets the output mode.
 *
 * Nothing is presented if the requested buffer has not been rendered.
 */
R3DAPI void R3D_SetOutputMode(R3D_Viewport* viewport, R3D_OutputMode mode);

#ifdef __cplusplus
} // extern "C"
#endif

/** @} */ // end of Viewport

#endif // R3D_VIEWPORT_H
