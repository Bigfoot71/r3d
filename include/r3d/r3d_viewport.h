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
#include <stdbool.h>
#include <stddef.h>

/**
 * @defgroup Viewport
 * @brief Independent rendering contexts.
 *
 * A viewport owns everything specific to one view of the scene:
 * its render targets, its history and its presentation settings.
 *
 * A default viewport is created by @ref R3D_Init(). Every function taking a
 * viewport accepts NULL to refer to it. Create additional viewports when
 * rendering several independent views in the same frame (split-screen, etc).
 *
 * ## Sizes
 *
 * Three sizes are involved when rendering with a viewport:
 *
 * - **Capacity**: the memory allocated by @ref R3D_LoadViewport().
 *   It is the largest image the viewport can render, and never changes.
 * - **Render size**: the number of pixels actually rendered, set with
 *   @ref R3D_SetRenderSize(). It can change at any time, without reallocation.
 * - **Output rectangle**: the area of the screen or texture where the
 *   image is displayed, given to @ref R3D_BeginPro().
 *
 * By default the render size is 0x0, which means "same as the output rectangle":
 * the image is rendered at exactly the size it is displayed.
 *
 * When the render size is different, R3D_End() resizes the image to the output rectangle:
 * - Smaller render size: upscaled with the upscale mode (faster, less sharp).
 * - Larger render size: downscaled with the downscale mode (supersampling, sharper, slower).
 *
 * A render size larger than the capacity is reduced to fit in it, keeping its shape.
 *
 * ## Usage
 *
 * ```c
 * R3D_Viewport* viewport = R3D_LoadViewport(1920, 1080);
 *
 * // Render half as many pixels per axis as the window has, then upscale with FSR
 * R3D_SetRenderSize(viewport, GetRenderWidth() / 2, GetRenderHeight() / 2);
 * R3D_SetUpscaleMode(viewport, R3D_UPSCALE_FSR);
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
    R3D_ANTI_ALIASING_MODE_TAA,   ///< Temporal AA. Accumulates jittered frames, smooths edges and shading aliasing, can ghost on fast motion. Upscales itself with @ref R3D_UPSCALE_NEAREST.
} R3D_AntiAliasingMode;

/**
 * @brief Quality presets for anti-aliasing.
 *
 * Presets adjust internal algorithm parameters (e.g. edge detection,
 * search steps, thresholds). Higher presets increase quality and GPU cost.
 *
 * @note Presets have no effect on the TAA.
 */
typedef enum R3D_AntiAliasingPreset {
    R3D_ANTI_ALIASING_PRESET_LOW,     ///< Performance-oriented preset with reduced quality.
    R3D_ANTI_ALIASING_PRESET_MEDIUM,  ///< Balanced quality/performance preset.
    R3D_ANTI_ALIASING_PRESET_HIGH,    ///< High quality preset with increased GPU cost.
    R3D_ANTI_ALIASING_PRESET_ULTRA,   ///< Maximum quality preset, highest performance cost.
    R3D_ANTI_ALIASING_PRESET_COUNT,   ///< Number of presets (not a valid preset value).
} R3D_AntiAliasingPreset;

/**
 * @brief How the image is placed when the render size and the output rectangle have different shapes.
 *
 * Has no effect while the render size follows the output rectangle (0x0).
 */
typedef enum R3D_AspectMode {
    R3D_ASPECT_EXPAND,      ///< Fills the whole output rectangle. The camera uses the output shape, so the scene is not distorted, only the pixels are stretched.
    R3D_ASPECT_KEEP         ///< Keeps the shape of the render size, centered in the output rectangle with empty bars on the sides (letterboxing).
} R3D_AspectMode;

/**
 * @brief Upscaling/filtering methods for rendering output.
 *
 * Applied when the render size is smaller than the output rectangle.
 *
 * @note With the TAA, NEAREST is replaced by a temporal upscaling, the TAA accumulates
 *       at the output size and recovers its details. The other modes upscale after the TAA.
 */
typedef enum R3D_UpscaleMode {
    R3D_UPSCALE_NEAREST,    ///< Nearest-neighbor upscaling: very fast, but produces blocky pixels. Temporal upscaling with the TAA.
    R3D_UPSCALE_LINEAR,     ///< Bilinear upscaling: very fast, smoother than nearest, but can appear blurry.
    R3D_UPSCALE_BICUBIC,    ///< Bicubic upscaling: slower, smoother, and less blurry than linear.
    R3D_UPSCALE_FSR,        ///< AMD FSR 1 (EASU + RCAS): edge adaptive and sharpened.
} R3D_UpscaleMode;

/**
 * @brief Downscaling/filtering methods for rendering output.
 *
 * Applied when the render size is larger than the output rectangle.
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
 * See the sizes section of the module description for the render size.
 */
typedef struct R3D_ViewportSettings {
    int renderWidth;                            ///< Rendered width in pixels, 0 with renderHeight to follow the output rectangle (default: 0)
    int renderHeight;                           ///< Rendered height in pixels, 0 with renderWidth to follow the output rectangle (default: 0)
    R3D_AspectMode aspectMode;                  ///< Placement when the render size and the output have different shapes (default: EXPAND)
    R3D_UpscaleMode upscaleMode;                ///< Filter used when the render size is smaller than the output (default: NEAREST)
    R3D_DownscaleMode downscaleMode;            ///< Filter used when the render size is larger than the output (default: NEAREST)
    R3D_AntiAliasingMode antiAliasingMode;      ///< Anti-aliasing mode (default: NONE)
    R3D_AntiAliasingPreset antiAliasingPreset;  ///< Anti-aliasing quality preset (default: MEDIUM)
    R3D_OutputMode outputMode;                  ///< Buffer presented by R3D_End() (default: SCENE)
    bool velocity;                              ///< Renders the velocity buffer even without temporal effect (default: false)
} R3D_ViewportSettings;

// ========================================
// DEFAULTS
// ========================================

#define R3D_VIEWPORT_SETTINGS_BASE                             \
    R3D_LITERAL(R3D_ViewportSettings) {                        \
        .renderWidth        = 0,                               \
        .renderHeight       = 0,                               \
        .aspectMode         = R3D_ASPECT_EXPAND,               \
        .upscaleMode        = R3D_UPSCALE_NEAREST,             \
        .downscaleMode      = R3D_DOWNSCALE_NEAREST,           \
        .antiAliasingMode   = R3D_ANTI_ALIASING_MODE_NONE,     \
        .antiAliasingPreset = R3D_ANTI_ALIASING_PRESET_MEDIUM, \
        .outputMode         = R3D_OUTPUT_SCENE,                \
        .velocity           = false,                           \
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
 * The capacity is the largest render size the viewport supports, it cannot be changed afterwards.
 * To render larger images, create a new viewport. It may be slightly rounded up internally.
 * Targets are allocated on first use.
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
 * @brief Gets the render size, 0x0 when it follows the output rectangle.
 */
R3DAPI void R3D_GetRenderSize(const R3D_Viewport* viewport, int* width, int* height);

/**
 * @brief Sets the number of pixels to render.
 *
 * Give 0x0 to render at the size of the output rectangle (default).
 * Otherwise both values must be greater than zero.
 *
 * To render at a fraction of the output, compute the size from it:
 * ```c
 * R3D_SetRenderSize(viewport, (int)(outputWidth * 0.75f), (int)(outputHeight * 0.75f));
 * ```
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
 * @brief Sets the aspect mode, used when the render size and the output rectangle have different shapes.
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

/**
 * @brief Tells if the velocity buffer is requested without temporal effect.
 */
R3DAPI bool R3D_IsVelocityEnabled(const R3D_Viewport* viewport);

/**
 * @brief Renders the velocity buffer even without temporal effect.
 *
 * The velocity is the motion of each pixel since the previous frame, readable by the screen
 * shaders (e.g. for a motion blur) and with @ref R3D_GetBufferVelocity().
 * The TAA always renders it, this setting is only needed without it.
 *
 * It costs an extra target written by the opaque surfaces, and keeps the previous state
 * of the skinned meshes, instance buffers and objects identified with @ref R3D_SetMotionKey().
 * Disabled by default.
 */
R3DAPI void R3D_SetVelocityEnabled(R3D_Viewport* viewport, bool enabled);

#ifdef __cplusplus
} // extern "C"
#endif

/** @} */ // end of Viewport

#endif // R3D_VIEWPORT_H
