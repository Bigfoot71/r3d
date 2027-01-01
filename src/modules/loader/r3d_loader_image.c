/* r3d_loader_image.c -- Internal R3D decoding of model images
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_loader_image.h"

#include <r3d_config.h>
#include <string.h>

#include "../../common/r3d_helper.h"
#include "../../common/r3d_image.h"

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static const char* detect_image_type(const unsigned char* data, int size)
{
    static const struct { const char* type; const char* magic; int length; } formats[] = {
        {".png", "\x89PNG",        4},
        {".jpg", "\xFF\xD8\xFF",   3},
        {".bmp", "BM",             2},
        {".gif", "GIF8",           4},
        {".qoi", "qoif",           4},
        {".dds", "DDS ",           4},
        {".psd", "8BPS",           4},
        {".hdr", "#?RADIANCE",    10},
        {".ktx", "\xABKTX",        4},
    };

    for (int i = 0; i < (int)R3D_ARRAY_SIZE(formats); i++)
    {
        if (size >= formats[i].length && memcmp(data, formats[i].magic, formats[i].length) == 0)
        {
            return formats[i].type;
        }
    }

    return NULL;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

Image r3d_loader_decode_image(const R3D_ModelDataImage* source, bool* owned)
{
    *owned = false;
    if (source->image.data) return source->image;

    Image image = {0};
    unsigned char* fileData = source->fileData;
    int dataSize = source->dataSize;

    if (fileData == NULL && source->fileName != NULL)
    {
        fileData = LoadFileData(source->fileName, &dataSize);
    }

    if (fileData != NULL)
    {
        // The extension is only used as a last resort, it is often wrong in model files
        const char* type = detect_image_type(fileData, dataSize);
        if (type == NULL && source->fileType[0] != '\0') type = source->fileType;
        if (type == NULL && source->fileName != NULL) type = GetFileExtension(source->fileName);

        image = r3d_image_load_from_memory(type, fileData, dataSize);
        if (fileData != source->fileData) UnloadFileData(fileData);
    }

    if (image.data == NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to load image: '%s'", source->fileName ? source->fileName : "embedded");
    }

    *owned = (image.data != NULL);

    return image;
}

void r3d_loader_decompress_image(Image* image, bool* owned)
{
    if (image->data == NULL || !r3d_image_is_compressed(image->format)) return;

    Image result = r3d_image_decompress(image);
    if (result.data == NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to decompress image, format not supported (%i)", image->format);
    }

    if (*owned) UnloadImage(*image);
    *owned = (result.data != NULL);
    *image = result;
}

Image r3d_loader_decode_orm(const R3D_ModelDataImage* images, const int sources[3], bool* owned)
{
    // Nothing to compose if only one image is used
    int single = R3D_MAX(sources[0], R3D_MAX(sources[1], sources[2]));
    for (int i = 0; i < 3; i++)
    {
        if (sources[i] >= 0 && sources[i] != single) single = -1;
    }
    if (single >= 0)
    {
        return r3d_loader_decode_image(&images[single], owned);
    }

    Image decoded[3] = {0};
    bool ownsDecoded[3] = {0};
    const Image* channels[3] = {0};

    for (int i = 0; i < 3; i++)
    {
        if (sources[i] < 0) continue;

        // Images are often shared by two channels
        for (int j = 0; j < i && channels[i] == NULL; j++)
        {
            if (sources[j] == sources[i]) channels[i] = channels[j];
        }

        if (channels[i] == NULL)
        {
            decoded[i] = r3d_loader_decode_image(&images[sources[i]], &ownsDecoded[i]);
            r3d_loader_decompress_image(&decoded[i], &ownsDecoded[i]);
            if (decoded[i].data) channels[i] = &decoded[i];
        }
    }

    Image result = r3d_image_compose_rgb(channels, WHITE);
    *owned = (result.data != NULL);

    for (int i = 0; i < 3; i++)
    {
        if (ownsDecoded[i]) UnloadImage(decoded[i]);
    }

    return result;
}
