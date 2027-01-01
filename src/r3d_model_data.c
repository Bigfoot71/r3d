/* r3d_model_data.c -- R3D Model Data Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_model_data.h>
#include <r3d_config.h>
#include <string.h>

#include "./modules/r3d_loader.h"
#include "./common/r3d_helper.h"

// ========================================
// INTERNAL FUNCTIONS
// ========================================

/* Adds a zeroed element to an array and returns it */
static void* append_element(void** array, int* count, size_t elementSize)
{
    *array = r3d_realloc(*array, (*count + 1) * elementSize);

    void* element = (char*)*array + *count * elementSize;
    memset(element, 0, elementSize);
    (*count)++;

    return element;
}

// ========================================
// PUBLIC API
// ========================================

R3D_ModelData R3D_LoadModelData(const char* fileName, R3D_ImportFlags flags)
{
    R3D_ModelData modelData;
    r3d_loader_load(&modelData, fileName, flags, true);
    return modelData;
}

R3D_ModelData R3D_LoadModelDataFromMemory(const char* fileType, const void* fileData, int dataSize, R3D_ImportFlags flags)
{
    R3D_ModelData modelData;
    r3d_loader_load_from_memory(&modelData, fileType, fileData, dataSize, flags, true);
    return modelData;
}

void R3D_UnloadModelData(R3D_ModelData modelData)
{
    for (int i = 0; i < modelData.meshCount; i++)
    {
        R3D_UnloadMeshData(modelData.meshes[i].data);
    }

    for (int i = 0; i < modelData.imageCount; i++)
    {
        UnloadImage(modelData.images[i].image);
        r3d_free(modelData.images[i].fileName);
        r3d_free(modelData.images[i].fileData);
    }

    // Without texture, only the memory is released
    r3d_free(modelData.skeleton.bones);
    r3d_free(modelData.skeleton.localBind);
    r3d_free(modelData.skeleton.modelBind);
    r3d_free(modelData.skeleton.invBind);

    R3D_UnloadAnimationLib(modelData.animLib);

    r3d_free(modelData.materials);
    r3d_free(modelData.meshes);
    r3d_free(modelData.images);
}

bool R3D_IsModelDataValid(R3D_ModelData modelData)
{
    return modelData.meshCount > 0 || modelData.materialCount > 0 ||
           modelData.skeleton.boneCount > 0 || modelData.animLib.count > 0;
}

bool R3D_DecodeModelDataImages(R3D_ModelData* modelData)
{
    return (modelData != NULL) && r3d_loader_decode_images(modelData);
}

R3D_ModelDataMesh* R3D_GetModelDataMesh(R3D_ModelData modelData, const char* meshName)
{
    for (int i = 0; i < modelData.meshCount; i++)
    {
        if (strcmp(modelData.meshes[i].name, meshName) == 0) return &modelData.meshes[i];
    }
    return NULL;
}

int R3D_AddModelDataMesh(R3D_ModelData* modelData, R3D_PrimitiveType type, R3D_MeshData mesh, int material, const char* name)
{
    R3D_ModelDataMesh* element = append_element((void**)&modelData->meshes, &modelData->meshCount, sizeof(*element));

    element->data     = mesh;
    element->type     = type;
    element->aabb     = R3D_CalculateMeshDataBoundingBox(mesh);
    element->material = material;
    if (name) r3d_string_copy(element->name, sizeof(element->name), name, strlen(name));

    return modelData->meshCount - 1;
}

int R3D_AddModelDataMaterial(R3D_ModelData* modelData, R3D_Material params, const char* name)
{
    R3D_ModelDataMaterial* element = append_element((void**)&modelData->materials, &modelData->materialCount, sizeof(*element));

    R3D_ModelDataTexture none = {.image = -1, .sampler = R3D_TEXTURE_SAMPLER_BASE};
    none.sampler.wrapU = TEXTURE_WRAP_REPEAT;
    none.sampler.wrapV = TEXTURE_WRAP_REPEAT;

    element->params    = params;
    element->albedo    = none;
    element->emission  = none;
    element->normal    = none;
    element->occlusion = none;
    element->roughness = none;
    element->metalness = none;
    if (name) r3d_string_copy(element->name, sizeof(element->name), name, strlen(name));

    return modelData->materialCount - 1;
}

int R3D_AddModelDataImage(R3D_ModelData* modelData, Image image)
{
    R3D_ModelDataImage* element = append_element((void**)&modelData->images, &modelData->imageCount, sizeof(*element));
    element->image = image;

    return modelData->imageCount - 1;
}

int R3D_AddModelDataImageFile(R3D_ModelData* modelData, const char* fileName)
{
    R3D_ModelDataImage* element = append_element((void**)&modelData->images, &modelData->imageCount, sizeof(*element));

    size_t length = strlen(fileName);
    element->fileName = r3d_zalloc(length + 1);
    memcpy(element->fileName, fileName, length);

    return modelData->imageCount - 1;
}

int R3D_AddModelDataImageFromMemory(R3D_ModelData* modelData, const char* fileType, const void* fileData, int dataSize)
{
    R3D_ModelDataImage* element = append_element((void**)&modelData->images, &modelData->imageCount, sizeof(*element));

    if (fileType) r3d_string_copy(element->fileType, sizeof(element->fileType), fileType, strlen(fileType));

    if (fileData != NULL && dataSize > 0)
    {
        element->fileData = r3d_zalloc(dataSize);
        element->dataSize = dataSize;
        memcpy(element->fileData, fileData, dataSize);
    }

    return modelData->imageCount - 1;
}

bool R3D_RegisterModelLoader(const char* fileExt, R3D_ModelLoader loader, void* userData)
{
    if (!r3d_loader_register(fileExt, loader, userData))
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to register model loader: invalid extension '%s'", fileExt ? fileExt : "");
        return false;
    }
    return true;
}
