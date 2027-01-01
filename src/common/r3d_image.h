/* r3d_image.h -- Common R3D Image Functions
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_COMMON_IMAGE_H
#define R3D_COMMON_IMAGE_H

#include <r3d/r3d_texture.h>
#include <stdbool.h>
#include <raylib.h>
#include <stddef.h>

#include "./r3d_math.h"

/**
 * Loads an image from a file, empty on failure.
 * DDS and KTX2 files are read by R3D, with their pixels left compressed. The others are read by raylib.
 */
Image r3d_image_load(const char* fileName);

/**
 * Same thing from the content of a file.
 * The type is not used for DDS and KTX2 files, which are recognized by their content.
 */
Image r3d_image_load_from_memory(const char* fileType, const unsigned char* fileData, int dataSize);

/**
 * Copy or resample a rectangular region from `src` into `dst`.
 *
 * Both rectangles are clipped to their image bounds. Automatically picks
 * the fastest strategy: raw memcpy (same size/format), per-pixel format
 * conversion (same size, different format), or bilinear resampling
 * (different size). Only mip level 0 of `dst` is affected. Compressed
 * pixel formats are not supported.
 */
void r3d_image_blit(Image* dst, const Image* src, r3d_rect_t dstRect, r3d_rect_t srcRect);

/**
 * Build an RGB image from up to 3 grayscale sources (R,G,B).
 * Missing channels use defaultColor.
 * Output size = max width/height of non-NULL inputs.
 * Channels are resampled with nearest-neighbor (16.16 fixed-point).
 */
Image r3d_image_compose_rgb(const Image* sources[3], Color defaultColor);

/**
 * Returns the size in bytes of an image, including its mipmaps. Zero if the format is not supported.
 */
size_t r3d_image_get_size(int width, int height, int mipmaps, int format);

/**
 * Indicates whether the pixels are stored in compressed blocks.
 */
bool r3d_image_is_compressed(int format);

/**
 * Decompresses the first level of an image in the closest raylib format.
 * Only the BC formats (DXT included) are supported, the result is empty for the others.
 */
Image r3d_image_decompress(const Image* image);

/**
 * Uploads the given image to a 2D texture, with its mipmaps generated if the sampler needs them.
 * The 'isColor' flag tries to load the texture in an sRGB format when supported.
 * Compressed images are decompressed if the GPU does not support their format.
 * The texture is empty on failure.
 */
Texture2D r3d_image_upload(const Image* image, const R3D_TextureSampler* sampler, bool isColor);

/**
 * Applies sampling parameters to a texture, generates its mipmaps if they are needed and missing.
 * Those of compressed textures cannot be generated, they are then not used.
 */
void r3d_image_set_sampler(Texture2D* texture, const R3D_TextureSampler* sampler);

/**
 * Makes the shaders read 1.0 in a channel of the texture (0 = red, 3 = alpha), regardless of its content.
 */
void r3d_image_set_white_channel(Texture2D* texture, int channel);

#endif // R3D_COMMON_IMAGE_H
