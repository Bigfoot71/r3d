/* r3d_material.c -- R3D Material Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_model_data.h>
#include <r3d/r3d_material.h>
#include <r3d/r3d_texture.h>
#include <r3d/r3d_utils.h>
#include <r3d_config.h>

#include "./modules/r3d_loader.h"
#include "./common/r3d_helper.h"
#include "./r3d_core_state.h"

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static R3D_Material* finish_materials(R3D_ModelTask* task, int* materialCount)
{
    R3D_Model model = {0};
    if (task != NULL) r3d_loader_finish(task, &model, NULL);

    if (materialCount) *materialCount = model.materialCount;

    return model.materials;
}

// ========================================
// PUBLIC API
// ========================================

R3D_Material R3D_GetDefaultMaterial(void)
{
    return R3D.material;
}

void R3D_SetDefaultMaterial(R3D_Material material)
{
    R3D.material = material;
}

R3D_Material* R3D_LoadMaterials(const char* fileName, int* materialCount)
{
    return finish_materials(r3d_loader_start(fileName, 0, R3D_LOADER_MATERIALS, true), materialCount);
}

R3D_Material* R3D_LoadMaterialsFromMemory(const char* fileType, const void* fileData, int dataSize, int* materialCount)
{
    R3D_ModelTask* task = r3d_loader_start_from_memory(fileType, fileData, dataSize, false, 0, R3D_LOADER_MATERIALS, true);
    return finish_materials(task, materialCount);
}

R3D_Material* R3D_LoadMaterialsFromData(R3D_ModelData modelData, int* materialCount)
{
    return finish_materials(r3d_loader_start_from_data(&modelData, R3D_LOADER_MATERIALS), materialCount);
}

void R3D_UnloadMaterial(R3D_Material material)
{
    R3D_UnloadAlbedoMap(material.albedo);
    R3D_UnloadEmissionMap(material.emission);
    R3D_UnloadNormalMap(material.normal);
    R3D_UnloadOrmMap(material.orm);
}

R3D_AlbedoMap R3D_LoadAlbedoMap(const char* fileName, Color color)
{
    R3D_AlbedoMap map = {0};
    map.texture = R3D_LoadTexture(fileName, true);
    map.color   = color;
    return map;
}

R3D_AlbedoMap R3D_LoadAlbedoMapFromMemory(const char* fileType, const void* fileData, int dataSize, Color color)
{
    R3D_AlbedoMap map = {0};
    map.texture = R3D_LoadTextureFromMemory(fileType, fileData, dataSize, true);
    map.color   = color;
    return map;
}

void R3D_UnloadAlbedoMap(R3D_AlbedoMap map)
{
    R3D_UnloadTexture(map.texture);
}

R3D_EmissionMap R3D_LoadEmissionMap(const char* fileName, Color color, float energy)
{
    R3D_EmissionMap map = {0};
    map.texture = R3D_LoadTexture(fileName, true);
    map.color   = color;
    map.energy  = energy;
    return map;
}

R3D_EmissionMap R3D_LoadEmissionMapFromMemory(const char* fileType, const void* fileData, int dataSize, Color color, float energy)
{
    R3D_EmissionMap map = {0};
    map.texture = R3D_LoadTextureFromMemory(fileType, fileData, dataSize, true);
    map.color   = color;
    map.energy  = energy;
    return map;
}

void R3D_UnloadEmissionMap(R3D_EmissionMap map)
{
    R3D_UnloadTexture(map.texture);
}

R3D_NormalMap R3D_LoadNormalMap(const char* fileName, float scale)
{
    R3D_NormalMap map = {0};
    map.texture = R3D_LoadTexture(fileName, false);
    map.scale   = scale;
    return map;
}

R3D_NormalMap R3D_LoadNormalMapFromMemory(const char* fileType, const void* fileData, int dataSize, float scale)
{
    R3D_NormalMap map = {0};
    map.texture = R3D_LoadTextureFromMemory(fileType, fileData, dataSize, false);
    map.scale   = scale;
    return map;
}

void R3D_UnloadNormalMap(R3D_NormalMap map)
{
    R3D_UnloadTexture(map.texture);
}

R3D_OrmMap R3D_LoadOrmMap(const char* fileName, float occlusion, float roughness, float metalness, float specular)
{
    R3D_OrmMap map = {0};
    map.texture   = R3D_LoadTexture(fileName, false);
    map.occlusion = occlusion;
    map.roughness = roughness;
    map.metalness = metalness;
    map.specular  = specular;
    return map;
}

R3D_OrmMap R3D_LoadOrmMapFromMemory(const char* fileType, const void* fileData, int dataSize,
                                    float occlusion, float roughness, float metalness, float specular)
{
    R3D_OrmMap map = {0};
    map.texture   = R3D_LoadTextureFromMemory(fileType, fileData, dataSize, false);
    map.occlusion = occlusion;
    map.roughness = roughness;
    map.metalness = metalness;
    map.specular  = specular;
    return map;
}

void R3D_UnloadOrmMap(R3D_OrmMap map)
{
    R3D_UnloadTexture(map.texture);
}
