/* r3d_loader_image.h -- Internal R3D decoding of model images
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_LOADER_IMAGE_H
#define R3D_LOADER_IMAGE_H

#include <r3d/r3d_model_data.h>
#include <stdbool.h>
#include <raylib.h>

// ========================================
// MODULE FUNCTIONS
// ========================================

/*
 * Returns the pixels of an image, empty on failure. They stay compressed if they are in the file.
 * The caller has to release them if 'owned' is true, otherwise they belong to the source.
 */
Image r3d_loader_decode_image(const R3D_ModelDataImage* source, bool* owned);

/*
 * Replaces a compressed image, to be able to read its pixels. Empty if its format is not supported.
 * The original is only released if it is owned.
 */
void r3d_loader_decompress_image(Image* image, bool* owned);

/*
 * Same thing as r3d_loader_decode_image() for an ORM map, 'sources' being the index of the image of each channel, -1 if none.
 * The content of the channels without image is not defined, they must be read as 1.0.
 */
Image r3d_loader_decode_orm(const R3D_ModelDataImage* images, const int sources[3], bool* owned);

#endif // R3D_LOADER_IMAGE_H
