/* r3d_core.h -- R3D Core Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_CORE_H
#define R3D_CORE_H

#include "./r3d_platform.h"
#include <raylib.h>
#include <stdint.h>

/**
 * @defgroup Core
 * @{
 */

// ========================================
// ENUMS TYPES
// ========================================

/**
 * @brief Configuration hints used to customize R3D before initialization.
 *
 * Hints must be set via @ref R3D_SetHint() before calling @ref R3D_Init().
 * Any hint not explicitly set falls back to its default value.
 *
 * @note Some hints may be clamped internally, accordingly to hardware limits.
 */
typedef enum R3D_Hint {
    R3D_HINT_MESH_VERTEX_BUFFER_CAPACITY,   ///< Initial vertex capacity of the global VBO. Default: 65'536
    R3D_HINT_MESH_INDEX_BUFFER_CAPACITY,    ///< Initial index capacity of the global EBO. Default: 131'072
    R3D_HINT_MESH_STREAMING_CAPACITY,       ///< Initial capacity for tracking freed mesh slots, relevant only for meshes loaded/unloaded at runtime. Default: 128
    R3D_HINT_DRAW_CALL_CAPACITY,            ///< Initial capacity of the CPU-side draw call list. Default: 1024
    R3D_HINT_PROBE_ILLUMINATION_MAX_ACTIVE, ///< Max illumination probes rendered simultaneously. Default: 32
    R3D_HINT_PROBE_REFLECTION_MAX_ACTIVE,   ///< Max reflection probes rendered simultaneously. Default: 8
    R3D_HINT_SHADOW_DIR_SIZE,               ///< Directional light shadow map size (px). Default: 4096
    R3D_HINT_SHADOW_SPOT_SIZE,              ///< Spot light shadow map size (px). Default: 2048
    R3D_HINT_SHADOW_OMNI_SIZE,              ///< Omni light shadow map size (px). Default: 2048
    R3D_HINT_IBL_IRRADIANCE_SIZE,           ///< Irradiance cubemap face size, shared by ambient IBL and probes (px). Default: 32
    R3D_HINT_IBL_PREFILTER_SIZE,            ///< Prefiltered cubemap face size, shared by ambient IBL and probes (px). Default: 128
    R3D_HINT_IBL_IRRADIANCE_QUALITY,        ///< Face size of the source level integrated into irradiance maps, ambient IBL and probes (px). Cost grows with its square. Default: 16
    R3D_HINT_IBL_PREFILTER_SAMPLES,         ///< Samples per texel when generating prefiltered maps, ambient IBL and probes. Default: 64
    R3D_HINT_DEFAULT_VIEWPORT_WIDTH,        ///< Capacity width of the default viewport (px), 0 = largest monitor. Default: 0
    R3D_HINT_DEFAULT_VIEWPORT_HEIGHT,       ///< Capacity height of the default viewport (px), 0 = largest monitor. Default: 0
    R3D_HINT_COUNT,                         ///< Sentinel, not a valid hint
} R3D_Hint;

// ========================================
// PUBLIC API
// ========================================

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Sets a configuration hint.
 * 
 * Must be called before @ref R3D_Init(), the window does not need to exist yet.
 * Texture sizes are limited to the GPU maximum during @ref R3D_Init().
 */
R3DAPI void R3D_SetHint(R3D_Hint hint, int value);

/**
 * @brief Returns the effective value of a hint.
 */
R3DAPI int R3D_GetHint(R3D_Hint hint);

/**
 * @brief Initializes the rendering engine.
 *
 * Creates the default viewport, whose capacity is the size of the largest
 * monitor unless overridden with the R3D_HINT_DEFAULT_VIEWPORT_* hints.
 *
 * @return True if the initialization is successful.
 */
R3DAPI bool R3D_Init(void);

/**
 * @brief Closes the rendering engine and deallocates all resources.
 * 
 * This function shuts down the rendering system and frees all allocated memory, 
 * including the resources associated with the created lights.
 */
R3DAPI void R3D_Close(void);

/**
 * @brief Sets the default texture filtering mode.
 * 
 * This function defines the default texture filter that will be applied to all subsequently 
 * loaded textures, including those used in materials, sprites, and other resources.
 * 
 * If a trilinear or anisotropic filter is selected, mipmaps will be automatically generated 
 * for the textures, but they will not be generated when using nearest or bilinear filtering.
 *
 * The default texture filter mode is `TEXTURE_FILTER_TRILINEAR`.
 * 
 * @param filter The texture filtering mode to be applied by default.
 */
R3DAPI void R3D_SetTextureFilter(TextureFilter filter);

/**
 * @brief Sets the default texture wrap mode.
 *
 * This function only affects textures that are loaded manually for material maps.
 * Textures loaded automatically during model import will use the wrap mode
 * defined in the model file itself.
 *
 * The default texture wrap mode is `TEXTURE_WRAP_CLAMP`.
 *
 * @param wrap The texture wrap mode to apply by default.
 */
R3DAPI void R3D_SetTextureWrap(TextureWrap wrap);

#ifdef __cplusplus
} // extern "C"
#endif

/** @} */ // end of Core

#endif // R3D_CORE_H
