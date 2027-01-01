/* r3d_texture.h -- R3D Texture Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_texture.h>

#include "./modules/r3d_texture.h"
#include "./common/r3d_image.h"
#include "./r3d_core_state.h"

// ========================================
// PUBLIC API
// ========================================

Texture2D R3D_LoadTexture(const char* fileName, bool isColor)
{
    return R3D_LoadTextureEx(fileName, R3D.textureSampler, isColor);
}

Texture2D R3D_LoadTextureEx(const char* fileName, R3D_TextureSampler sampler, bool isColor)
{
    Texture2D texture = {0};

    Image image = r3d_image_load(fileName);
    if (!IsImageValid(image))
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to load texture (path: '%s')", fileName);
        return texture;
    }

    texture = r3d_image_upload(&image, &sampler, isColor);

    if (texture.id != 0)
    {
        R3D_TRACELOG(LOG_INFO, "Texture loaded successfully (path: '%s')", fileName);
    }
    else
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to load texture (path: '%s')", fileName);
    }

    UnloadImage(image);

    return texture;
}

Texture2D R3D_LoadTextureFromImage(Image image, bool isColor)
{
    return R3D_LoadTextureFromImageEx(image, R3D.textureSampler, isColor);
}

Texture2D R3D_LoadTextureFromImageEx(Image image, R3D_TextureSampler sampler, bool isColor)
{
    Texture2D texture = r3d_image_upload(&image, &sampler, isColor);

    if (texture.id != 0)
    {
        R3D_TRACELOG(LOG_INFO, "Texture loaded successfully from image");
    }
    else
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to load texture from image");
    }

    return texture;
}

Texture2D R3D_LoadTextureFromMemory(const char* fileType, const void* fileData, int dataSize, bool isColor)
{
    return R3D_LoadTextureFromMemoryEx(fileType, fileData, dataSize, R3D.textureSampler, isColor);
}

Texture2D R3D_LoadTextureFromMemoryEx(const char* fileType, const void* fileData, int dataSize, R3D_TextureSampler sampler, bool isColor)
{
    Texture2D texture = {0};

    Image image = r3d_image_load_from_memory(fileType, fileData, dataSize);
    if (!IsImageValid(image))
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to load texture from memory (type: '%s')", fileType);
        return texture;
    }

    texture = r3d_image_upload(&image, &sampler, isColor);

    if (texture.id != 0)
    {
        R3D_TRACELOG(LOG_INFO, "Texture loaded successfully from memory (type: '%s')", fileType);
    }
    else
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to load texture from memory (type: '%s')", fileType);
    }

    UnloadImage(image);

    return texture;
}

void R3D_SetTextureSampler(Texture2D* texture, R3D_TextureSampler sampler)
{
    if (texture == NULL || texture->id == 0 || r3d_texture_is_default(texture->id))
    {
        return;
    }

    r3d_image_set_sampler(texture, &sampler);
}

R3D_TextureSampler R3D_GetDefaultTextureSampler(void)
{
    return R3D.textureSampler;
}

void R3D_SetDefaultTextureSampler(R3D_TextureSampler sampler)
{
    R3D.textureSampler = sampler;
}

void R3D_UnloadTexture(Texture2D texture)
{
    if (texture.id == 0 || r3d_texture_is_default(texture.id))
    {
        return;
    }

    UnloadTexture(texture);
}
