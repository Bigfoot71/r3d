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
 * @brief Formats of the pixels of an `Image` or a `Texture2D`.
 *
 * The first ones have the same values as the `PixelFormat` of raylib, the last ones are specific to R3D.
 * The image functions of raylib do not support the latter.
 *
 * @note There is no sRGB format, this is chosen when the texture is created, for compressed formats too.
 */
typedef enum R3D_PixelFormat {

    // Same values as raylib
    R3D_PIXELFORMAT_UNCOMPRESSED_GRAYSCALE = 1,         ///< 8 bpp, read as gray.
    R3D_PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA,            ///< 16 bpp, gray and alpha.
    R3D_PIXELFORMAT_UNCOMPRESSED_R5G6B5,                ///< 16 bpp.
    R3D_PIXELFORMAT_UNCOMPRESSED_R8G8B8,                ///< 24 bpp.
    R3D_PIXELFORMAT_UNCOMPRESSED_R5G5B5A1,              ///< 16 bpp.
    R3D_PIXELFORMAT_UNCOMPRESSED_R4G4B4A4,              ///< 16 bpp.
    R3D_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,              ///< 32 bpp.
    R3D_PIXELFORMAT_UNCOMPRESSED_R32,                   ///< 32 bpp, float.
    R3D_PIXELFORMAT_UNCOMPRESSED_R32G32B32,             ///< 96 bpp, float.
    R3D_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32,          ///< 128 bpp, float.
    R3D_PIXELFORMAT_UNCOMPRESSED_R16,                   ///< 16 bpp, half float.
    R3D_PIXELFORMAT_UNCOMPRESSED_R16G16B16,             ///< 48 bpp, half float.
    R3D_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16,          ///< 64 bpp, half float.
    R3D_PIXELFORMAT_COMPRESSED_DXT1_RGB,                ///< 4 bpp, also called BC1.
    R3D_PIXELFORMAT_COMPRESSED_DXT1_RGBA,               ///< 4 bpp, also called BC1, 1 bit alpha.
    R3D_PIXELFORMAT_COMPRESSED_DXT3_RGBA,               ///< 8 bpp, also called BC2.
    R3D_PIXELFORMAT_COMPRESSED_DXT5_RGBA,               ///< 8 bpp, also called BC3.
    R3D_PIXELFORMAT_COMPRESSED_ETC1_RGB,                ///< 4 bpp.
    R3D_PIXELFORMAT_COMPRESSED_ETC2_RGB,                ///< 4 bpp.
    R3D_PIXELFORMAT_COMPRESSED_ETC2_EAC_RGBA,           ///< 8 bpp.
    R3D_PIXELFORMAT_COMPRESSED_PVRT_RGB,                ///< 4 bpp, not supported by R3D.
    R3D_PIXELFORMAT_COMPRESSED_PVRT_RGBA,               ///< 4 bpp, not supported by R3D.
    R3D_PIXELFORMAT_COMPRESSED_ASTC_4x4_RGBA,           ///< 8 bpp.
    R3D_PIXELFORMAT_COMPRESSED_ASTC_8x8_RGBA,           ///< 2 bpp.

    // Specific to R3D
    R3D_PIXELFORMAT_COMPRESSED_BC4_R = 1000,            ///< 4 bpp, read as gray.
    R3D_PIXELFORMAT_COMPRESSED_BC5_RG,                  ///< 8 bpp, for normal maps.
    R3D_PIXELFORMAT_COMPRESSED_BC6H_RGB,                ///< 8 bpp, unsigned half float, for HDR.
    R3D_PIXELFORMAT_COMPRESSED_BC7_RGBA,                ///< 8 bpp.

} R3D_PixelFormat;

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
    R3D_MipmapMode mipmapMode;      ///< Use of the mipmaps, generated if they are missing and the texture is not compressed (default: LINEAR)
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
 * In addition to the formats of raylib, compressed textures can be loaded from DDS and KTX2 files. They stay
 * compressed on the GPU, and are only decompressed if it does not support their format (BC formats only).
 *
 * If 'isColor' is true, the texture is loaded using the currently defined color space (sRGB by default).
 * The default sampler is used, see R3D_SetDefaultTextureSampler().
 *
 * @note Basis Universal and supercompressed KTX2 files are not supported.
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
 * @param image The source image, see R3D_PixelFormat for the supported formats.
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
 * Generates its mipmaps if they are needed and missing, except if it is compressed.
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
