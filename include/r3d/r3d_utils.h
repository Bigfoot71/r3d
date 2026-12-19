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
R3DAPI Texture2D R3D_GetTextureWhite(void);

/**
 * @brief Retrieves a default black texture.
 *
 * This texture is fully black (0,0,0,1), useful for masking or default values.
 *
 * @return A black texture.
 */
R3DAPI Texture2D R3D_GetTextureBlack(void);

/**
 * @brief Retrieves a default normal map texture.
 *
 * This texture represents a neutral normal map (0.5, 0.5, 1.0), which applies no normal variation.
 *
 * @return A neutral normal texture.
 */
R3DAPI Texture2D R3D_GetTextureNormal(void);

// ----------------------------------------
// UTILS: Render Texture Retrieval Functions
// ----------------------------------------

/**
 * @brief Retrieves the buffer containing the scene's albedo.
 *
 * This texture is an RGB10_A2 texture containing the linear albedo
 * of the opaque surfaces, the alpha channel is unused.
 *
 * @note Only opaque surfaces and decals write it, it is zero on the background.
 * @note The texture has the size of the viewport capacity, only the part
 *       matching the last render size is valid.
 * @note The format field is set to R8G8B8A8, raylib has no RGB10_A2 format.
 *
 * @param viewport Viewport to get the buffer from, NULL for the default one.
 * @return The albedo buffer texture.
 */
R3DAPI Texture2D R3D_GetBufferAlbedo(const R3D_Viewport* viewport);

/**
 * @brief Retrieves the buffer containing the scene's normal data.
 *
 * This texture stores octahedral-compressed world space normals
 * using two 16-bit per-channel RG components.
 *
 * @note You can find the decoding functions in 'shaders/include/lib/math.glsl'.
 * @note Only opaque surfaces and decals write it, it is zero on the background.
 * @note The texture has the size of the viewport capacity, only the part
 *       matching the last render size is valid.
 *
 * @param viewport Viewport to get the buffer from, NULL for the default one.
 * @return The normal buffer texture.
 */
R3DAPI Texture2D R3D_GetBufferNormal(const R3D_Viewport* viewport);

/**
 * @brief Retrieves the buffer containing the scene's material properties.
 *
 * This texture is an RGBA8 texture containing the occlusion (R),
 * the roughness (G), the metalness (B) and the specular (A)
 * of the opaque surfaces.
 *
 * @note Only opaque surfaces and decals write it, it is zero on the background.
 * @note The texture has the size of the viewport capacity, only the part
 *       matching the last render size is valid.
 *
 * @param viewport Viewport to get the buffer from, NULL for the default one.
 * @return The ORM buffer texture.
 */
R3DAPI Texture2D R3D_GetBufferORM(const R3D_Viewport* viewport);

/**
 * @brief Retrieves the final depth buffer.
 *
 * This texture is an R16F texture containing the linear depth,
 * the distance from the camera along the view axis, between
 * the near and far clipping planes.
 *
 * The texture is intended for post-processing effects outside of R3D
 * that require access to linear depth information.
 *
 * @note The texture has the size of the viewport capacity, only the part
 *       matching the last render size is valid.
 *
 * @param viewport Viewport to get the buffer from, NULL for the default one.
 * @return The final depth buffer texture (R16F, linear depth).
 */
R3DAPI Texture2D R3D_GetBufferDepth(const R3D_Viewport* viewport);

/**
 * @brief Retrieves the buffer containing the motion of each pixel since the previous frame.
 *
 * This texture is an RG16F texture containing the motion in screen UV,
 * the position of a pixel on the previous frame is its UV minus its velocity.
 * It is rendered with TAA, temporal upscaling, or when enabled with @ref R3D_SetVelocityEnabled().
 *
 * @note Only opaque surfaces write it, the other pixels hold 65504 and only move
 *       with the camera, their motion can be found from their depth and the camera matrices.
 * @note The texture has the size of the viewport capacity, only the part
 *       matching the last render size is valid.
 * @note The format field is set to R32, raylib has no RG16F format.
 *
 * @param viewport Viewport to get the buffer from, NULL for the default one.
 * @return The velocity buffer texture, with an id of 0 if the last render did not produce it.
 */
R3DAPI Texture2D R3D_GetBufferVelocity(const R3D_Viewport* viewport);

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
