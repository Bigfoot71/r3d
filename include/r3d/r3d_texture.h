/* r3d_texture.h -- R3D Texture Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_TEXTURE_H
#define R3D_TEXTURE_H

#include "./r3d_platform.h"
#include <raylib.h>

/**
 * @defgroup Texture
 * @{
 */

// ========================================
// CONSTANTS
// ========================================

/**
 * @brief Default texture sampler configuration.
 *
 * Trilinear filtering, without anisotropy nor repetition.
 */
#define R3D_TEXTURE_SAMPLER_BASE                \
    R3D_LITERAL(R3D_TextureSampler) {           \
        .wrapU = TEXTURE_WRAP_CLAMP,            \
        .wrapV = TEXTURE_WRAP_CLAMP,            \
        .minFilter = R3D_TEXTURE_FILTER_LINEAR, \
        .magFilter = R3D_TEXTURE_FILTER_LINEAR, \
        .mipmapMode = R3D_MIPMAP_LINEAR,        \
        .anisotropy = 1.0f,                     \
    }

// ========================================
// ENUMS TYPES
// ========================================

/**
 * @brief Filters used to read a texture.
 */
typedef enum R3D_TextureFilter {
    R3D_TEXTURE_FILTER_NEAREST,     ///< Uses the nearest texel.
    R3D_TEXTURE_FILTER_LINEAR       ///< Interpolates the nearest texels.
} R3D_TextureFilter;

/**
 * @brief Ways of using the mipmaps of a texture.
 */
typedef enum R3D_MipmapMode {
    R3D_MIPMAP_NONE,                ///< Mipmaps are not used.
    R3D_MIPMAP_NEAREST,             ///< Uses the nearest mipmap.
    R3D_MIPMAP_LINEAR               ///< Interpolates the two nearest mipmaps.
} R3D_MipmapMode;

// ========================================
// STRUCTS TYPES
// ========================================

/**
 * @brief Describes how a texture is read by the shaders.
 */
typedef struct R3D_TextureSampler {
    TextureWrap wrapU;              ///< Horizontal wrap mode (default: CLAMP)
    TextureWrap wrapV;              ///< Vertical wrap mode (default: CLAMP)
    R3D_TextureFilter minFilter;    ///< Filter used when the texture is reduced (default: LINEAR)
    R3D_TextureFilter magFilter;    ///< Filter used when the texture is enlarged (default: LINEAR)
    R3D_MipmapMode mipmapMode;      ///< Use of the mipmaps, generated if they are missing (default: LINEAR)
    float anisotropy;               ///< Maximum anisotropy, limited to what the GPU supports. Ignored if 'minFilter' is NEAREST (default: 1.0f)
} R3D_TextureSampler;

// ========================================
// PUBLIC API
// ========================================

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Loads a texture from the specified file path.
 *
 * If 'isColor' is true, the texture is loaded using the currently defined color space (sRGB by default).
 * The default sampler is used, see R3D_SetDefaultTextureSampler().
 *
 * @param fileName The path to the texture file.
 * @param isColor Whether the texture should be treated as color data.
 * @return The loaded texture.
 */
R3DAPI Texture2D R3D_LoadTexture(const char* fileName, bool isColor);

/**
 * @brief Loads a texture from the specified file path.
 *
 * If 'isColor' is true, the texture is loaded using the currently defined color space (sRGB by default).
 *
 * @param fileName The path to the texture file.
 * @param sampler The sampling parameters of the texture.
 * @param isColor Whether the texture should be treated as color data.
 * @return The loaded texture.
 */
R3DAPI Texture2D R3D_LoadTextureEx(const char* fileName, R3D_TextureSampler sampler, bool isColor);

/**
 * @brief Loads a texture from the specified image.
 *
 * If 'isColor' is true, the texture is loaded using the currently defined color space (sRGB by default).
 * The default sampler is used, see R3D_SetDefaultTextureSampler().
 *
 * @param image The source image.
 * @param isColor Whether the texture should be treated as color data.
 * @return The loaded texture.
 */
R3DAPI Texture2D R3D_LoadTextureFromImage(Image image, bool isColor);

/**
 * @brief Loads a texture from the specified image.
 *
 * If 'isColor' is true, the texture is loaded using the currently defined color space (sRGB by default).
 *
 * @param image The source image.
 * @param sampler The sampling parameters of the texture.
 * @param isColor Whether the texture should be treated as color data.
 * @return The loaded texture.
 */
R3DAPI Texture2D R3D_LoadTextureFromImageEx(Image image, R3D_TextureSampler sampler, bool isColor);

/**
 * @brief Loads a texture directly from memory.
 *
 * If 'isColor' is true, the texture is loaded using the currently defined color space (sRGB by default).
 * The default sampler is used, see R3D_SetDefaultTextureSampler().
 *
 * @param fileType The file type/extension used to interpret the data.
 * @param fileData A pointer to the file data in memory.
 * @param dataSize The size of the file data in bytes.
 * @param isColor Whether the texture should be treated as color data.
 * @return The loaded texture.
 */
R3DAPI Texture2D R3D_LoadTextureFromMemory(const char* fileType, const void* fileData, int dataSize, bool isColor);

/**
 * @brief Loads a texture directly from memory.
 *
 * If 'isColor' is true, the texture is loaded using the currently defined color space (sRGB by default).
 *
 * @param fileType The file type/extension used to interpret the data.
 * @param fileData A pointer to the file data in memory.
 * @param dataSize The size of the file data in bytes.
 * @param sampler The sampling parameters of the texture.
 * @param isColor Whether the texture should be treated as color data.
 * @return The loaded texture.
 */
R3DAPI Texture2D R3D_LoadTextureFromMemoryEx(const char* fileType, const void* fileData, int dataSize, R3D_TextureSampler sampler, bool isColor);

/**
 * @brief Changes the sampling parameters of a texture.
 *
 * Generates its mipmaps if they are needed and missing.
 *
 * @param texture The texture to modify. All the materials using it are affected.
 * @param sampler The sampling parameters to apply.
 */
R3DAPI void R3D_SetTextureSampler(Texture2D* texture, R3D_TextureSampler sampler);

/**
 * @brief Gets the default sampling parameters of textures.
 * @return The current default sampler, `R3D_TEXTURE_SAMPLER_BASE` if it has not been changed.
 */
R3DAPI R3D_TextureSampler R3D_GetDefaultTextureSampler(void);

/**
 * @brief Sets the default sampling parameters of textures.
 *
 * Only affects the textures loaded afterwards.
 *
 * Models use the parameters defined in their file, the default ones only replace those that are missing.
 * This is always the case of the anisotropy. Their textures are repeated unless the file says otherwise.
 *
 * @param sampler The sampling parameters to use by default.
 */
R3DAPI void R3D_SetDefaultTextureSampler(R3D_TextureSampler sampler);

/**
 * @brief Unloads a texture.
 *
 * This function calls raylib's `UnloadTexture` internally, while ensuring that
 * the provided texture is not an internal r3d texture.
 *
 * @param texture The texture to unload.
 */
R3DAPI void R3D_UnloadTexture(Texture2D texture);

#ifdef __cplusplus
} // extern "C"
#endif

/** @} */ // end of Texture

#endif // R3D_TEXTURE_H
