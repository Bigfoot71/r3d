/* r3d_utils.h -- R3D Utility Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_UTILS_H
#define R3D_UTILS_H

#include "./r3d_platform.h"
#include "./r3d_viewport.h"
#include <raylib.h>

/**
 * @defgroup Utils Utility Functions
 * @brief Defines some utility functions, including access to internal data, useful for adding additional effects.
 * @{
 */

#ifdef __cplusplus
extern "C" {
#endif

// ----------------------------------------
// UTILS: Default Texture Retrieval Functions
// ----------------------------------------

/**
 * @brief Retrieves a default white texture.
 *
 * This texture is fully white (1,1,1,1), useful for default material properties.
 *
 * @return A white texture.
 */
R3DAPI Texture2D R3D_GetWhiteTexture(void);

/**
 * @brief Retrieves a default black texture.
 *
 * This texture is fully black (0,0,0,1), useful for masking or default values.
 *
 * @return A black texture.
 */
R3DAPI Texture2D R3D_GetBlackTexture(void);

/**
 * @brief Retrieves a default normal map texture.
 *
 * This texture represents a neutral normal map (0.5, 0.5, 1.0), which applies no normal variation.
 *
 * @return A neutral normal texture.
 */
R3DAPI Texture2D R3D_GetNormalTexture(void);

// ----------------------------------------
// UTILS: Render Texture Retrieval Functions
// ----------------------------------------

/**
 * @brief Retrieves the buffer containing the scene's normal data.
 *
 * This texture stores octahedral-compressed normals using two 16-bit per-channel RG components.
 *
 * @note You can find the decoding functions in 'shaders/include/math.glsl'.
 * @note The texture has the size of the viewport capacity, only the part
 *       matching the last render size is valid.
 *
 * @param viewport Viewport to get the buffer from, NULL for the default one.
 * @return The normal buffer texture.
 */
R3DAPI Texture2D R3D_GetBufferNormal(const R3D_Viewport* viewport);

/**
 * @brief Retrieves the final depth buffer.
 *
 * This texture is an R16 texture containing a linear depth value
 * normalized between the near and far clipping planes.
 *
 * The texture is intended for post-processing effects outside of R3D
 * that require access to linear depth information.
 *
 * @note The texture has the size of the viewport capacity, only the part
 *       matching the last render size is valid.
 *
 * @param viewport Viewport to get the buffer from, NULL for the default one.
 * @return The final depth buffer texture (R16, linear depth).
 */
R3DAPI Texture2D R3D_GetBufferDepth(const R3D_Viewport* viewport);

// ----------------------------------------
// UTILS: Camera Matrices Retrieval Functions
// ----------------------------------------

/**
 * @brief Retrieves the view matrix.
 *
 * This matrix represents the camera's transformation from world space to view space.
 * It is updated at the last call to 'R3D_Begin'.
 *
 * @return The current view matrix.
 */
R3DAPI Matrix R3D_GetMatrixView(void);

/**
 * @brief Retrieves the inverse view matrix.
 *
 * This matrix transforms coordinates from view space back to world space.
 * It is updated at the last call to 'R3D_Begin'.
 *
 * @return The current inverse view matrix.
 */
R3DAPI Matrix R3D_GetMatrixInvView(void);

/**
 * @brief Retrieves the projection matrix.
 *
 * This matrix defines the transformation from view space to clip space.
 * It is updated at the last call to 'R3D_Begin'.
 *
 * @return The current projection matrix.
 */
R3DAPI Matrix R3D_GetMatrixProjection(void);

/**
 * @brief Retrieves the inverse projection matrix.
 *
 * This matrix transforms coordinates from clip space back to view space.
 * It is updated at the last call to 'R3D_Begin'.
 *
 * @return The current inverse projection matrix.
 */
R3DAPI Matrix R3D_GetMatrixInvProjection(void);

/**
 * @brief Retrieves the view-projection matrix.
 *
 * This matrix represents the transformation from world space to clip space.
 * It is updated at the last call to 'R3D_Begin'.
 *
 * @return The current view-projection matrix.
 */
R3DAPI Matrix R3D_GetMatrixViewProjection(void);

#ifdef __cplusplus
} // extern "C"
#endif

/** @} */ // end of Utils

#endif // R3D_UTILS_H
