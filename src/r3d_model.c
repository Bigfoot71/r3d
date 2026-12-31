/* r3d_model.c -- R3D Model Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_material.h>
#include <r3d/r3d_skeleton.h>
#include <r3d/r3d_model.h>
#include <r3d/r3d_mesh.h>
#include <r3d_config.h>
#include <string.h>

#include "./modules/r3d_loader.h"
#include "./common/r3d_helper.h"

// ========================================
// INTERNAL FUNCTIONS
// ========================================

/* Waits for the end of the task and takes its model, with its animations if 'animLib' is not null */
static bool finish_task(R3D_ModelTask* task, R3D_Model* model, R3D_AnimationLib* animLib)
{
    R3D_ModelData data = {0};

    *model = (R3D_Model) {0};
    if (animLib != NULL) *animLib = (R3D_AnimationLib) {0};
    if (task == NULL || !r3d_loader_finish(task, model, animLib ? &data : NULL)) return false;

    if (animLib != NULL)
    {
        *animLib = data.animLib;
        data.animLib = (R3D_AnimationLib) {0};
        R3D_UnloadModelData(data);
    }

    return true;
}

/* Same thing with logs, for the blocking functions */
static R3D_Model load_model(R3D_ModelTask* task, R3D_AnimationLib* animLib, const char* name)
{
    R3D_Model model;

    if (!finish_task(task, &model, animLib))
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to load model: '%s'", name);
        return model;
    }

    R3D_TRACELOG(LOG_INFO, "Model loaded successfully: '%s'", name);
    R3D_TRACELOG(LOG_INFO, "    > Materials count: %i", model.materialCount);
    R3D_TRACELOG(LOG_INFO, "    > Meshes count: %i", model.meshCount);
    R3D_TRACELOG(LOG_INFO, "    > Bones count: %i", model.skeleton.boneCount);
    if (animLib) R3D_TRACELOG(LOG_INFO, "    > Animations count: %i", animLib->count);

    return model;
}

// ========================================
// PUBLIC API
// ========================================

R3D_Model R3D_LoadModel(const char* fileName)
{
    return R3D_LoadModelEx(fileName, 0, NULL);
}

R3D_Model R3D_LoadModelEx(const char* fileName, R3D_ImportFlags flags, R3D_AnimationLib* animLib)
{
    R3D_ModelTask* task = r3d_loader_start(fileName, flags, R3D_LOADER_MODEL, true);
    return load_model(task, animLib, fileName ? fileName : "");
}

R3D_Model R3D_LoadModelFromMemory(const char* fileType, const void* fileData, int dataSize)
{
    return R3D_LoadModelFromMemoryEx(fileType, fileData, dataSize, 0, NULL);
}

R3D_Model R3D_LoadModelFromMemoryEx(const char* fileType, const void* fileData, int dataSize,
                                    R3D_ImportFlags flags, R3D_AnimationLib* animLib)
{
    R3D_ModelTask* task = r3d_loader_start_from_memory(fileType, fileData, dataSize, false, flags, R3D_LOADER_MODEL, true);
    return load_model(task, animLib, "memory data");
}

R3D_Model R3D_LoadModelFromData(R3D_ModelData modelData)
{
    return load_model(r3d_loader_start_from_data(&modelData, R3D_LOADER_MODEL), NULL, "model data");
}

R3D_ModelTask* R3D_LoadModelAsync(const char* fileName, R3D_ImportFlags flags)
{
    return r3d_loader_start(fileName, flags, R3D_LOADER_MODEL, false);
}

R3D_ModelTask* R3D_LoadModelFromMemoryAsync(const char* fileType, const void* fileData, int dataSize, R3D_ImportFlags flags)
{
    return r3d_loader_start_from_memory(fileType, fileData, dataSize, true, flags, R3D_LOADER_MODEL, false);
}

void R3D_UpdateModelTasks(float budgetMs)
{
    r3d_loader_update(budgetMs / 1000.0);
}

bool R3D_IsModelTaskDone(R3D_ModelTask* task)
{
    return (task == NULL) || r3d_loader_is_done(task);
}

float R3D_GetModelTaskProgress(R3D_ModelTask* task)
{
    return (task == NULL) ? 1.0f : r3d_loader_progress(task);
}

R3D_Model R3D_FinishModelTask(R3D_ModelTask* task, R3D_AnimationLib* animLib)
{
    R3D_Model model;
    finish_task(task, &model, animLib);
    return model;
}

void R3D_CancelModelTask(R3D_ModelTask* task)
{
    if (task != NULL) r3d_loader_cancel(task);
}

void R3D_UnloadModel(R3D_Model model, bool unloadMaterials)
{
    R3D_UnloadSkeleton(model.skeleton);

    if (model.meshes != NULL)
    {
        for (int i = 0; i < model.meshCount; i++)
        {
            R3D_UnloadMesh(model.meshes[i]);
        }
    }

    if (unloadMaterials && model.materials != NULL)
    {
        for (int i = 0; i < model.materialCount; i++)
        {
            R3D_UnloadMaterial(model.materials[i]);
        }
    }

    r3d_free(model.meshMaterials);
    r3d_free(model.materials);
    r3d_free(model.meshNames);
    r3d_free(model.meshes);
}

int R3D_GetModelMeshIndex(R3D_Model model, const char* meshName)
{
    if (model.meshNames == NULL) return -1;

    for (int i = 0; i < model.meshCount; i++)
    {
        if (strncmp(model.meshNames[i], meshName, sizeof(R3D_MeshName)) == 0) {
            return i;
        }
    }

    return -1;
}

R3D_Mesh* R3D_GetModelMesh(R3D_Model model, const char* meshName)
{
    int index = R3D_GetModelMeshIndex(model, meshName);
    return index >= 0 ? &model.meshes[index] : NULL;
}
