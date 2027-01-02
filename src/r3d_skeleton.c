/* r3d_skeleton.h -- R3D Skeleton Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_model_data.h>
#include <r3d/r3d_skeleton.h>
#include <r3d_config.h>
#include <raymath.h>
#include <stddef.h>
#include <string.h>
#include <glad.h>

#include "./modules/r3d_loader.h"
#include "./common/r3d_helper.h"
#include "./common/r3d_stack.h"
#include "./r3d_core_state.h"

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static void* copy_array(const void* src, size_t size)
{
    void* dst = r3d_zalloc(size);
    memcpy(dst, src, size);
    return dst;
}

/* Uploads the skeleton of the model data, and releases the data */
static R3D_Skeleton take_skeleton(R3D_ModelData modelData, const char* name)
{
    R3D_Skeleton skeleton = R3D_LoadSkeletonFromData(modelData);
    R3D_UnloadModelData(modelData);

    if (skeleton.boneCount > 0) R3D_TRACELOG(LOG_INFO, "Skeleton loaded successfully (%d bones): '%s'", skeleton.boneCount, name);
    else R3D_TRACELOG(LOG_WARNING, "Failed to load skeleton: '%s'", name);

    return skeleton;
}

// ========================================
// PUBLIC API
// ========================================

R3D_Skeleton R3D_LoadSkeleton(const char* fileName)
{
    R3D_ModelData modelData;
    r3d_loader_load(&modelData, fileName, 0, false);
    return take_skeleton(modelData, fileName ? fileName : "");
}

R3D_Skeleton R3D_LoadSkeletonFromMemory(const char* fileType, const void* fileData, int dataSize)
{
    R3D_ModelData modelData;
    r3d_loader_load_from_memory(&modelData, fileType, fileData, dataSize, 0, false);
    return take_skeleton(modelData, "memory data");
}

R3D_Skeleton R3D_LoadSkeletonFromData(R3D_ModelData modelData)
{
    R3D_Skeleton skeleton = {0};
    const R3D_Skeleton* src = &modelData.skeleton;
    int count = src->boneCount;
    if (count == 0) return skeleton;

    if (!src->bones || !src->localBind || !src->modelBind || !src->invBind)
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to load skeleton: incomplete model data");
        return skeleton;
    }

    skeleton.boneCount = count;
    skeleton.rootBind  = src->rootBind;
    skeleton.bones     = copy_array(src->bones, count * sizeof(*src->bones));
    skeleton.localBind = copy_array(src->localBind, count * sizeof(Matrix));
    skeleton.modelBind = copy_array(src->modelBind, count * sizeof(Matrix));
    skeleton.invBind   = copy_array(src->invBind, count * sizeof(Matrix));

    size_t size = count * sizeof(Matrix);

    R3D_STACK_SCOPE(&R3D.stack, size)
    {
        Matrix* skinBuffer = r3d_stack_alloc(&R3D.stack, size);
        for (int i = 0; i < count; i++)
        {
            skinBuffer[i] = MatrixMultiply(skeleton.invBind[i], skeleton.modelBind[i]);
        }

        glGenTextures(1, &skeleton.skinTexture);
        glBindTexture(GL_TEXTURE_1D, skeleton.skinTexture);
        glTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA32F, 4 * count, 0, GL_RGBA, GL_FLOAT, skinBuffer);
        glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_1D, 0);
    }

    return skeleton;
}

void R3D_UnloadSkeleton(R3D_Skeleton skeleton)
{
    if (skeleton.skinTexture > 0)
    {
        glDeleteTextures(1, &skeleton.skinTexture);
    }

    r3d_free(skeleton.bones);
    r3d_free(skeleton.invBind);
    r3d_free(skeleton.modelBind);
    r3d_free(skeleton.localBind);
}

bool R3D_IsSkeletonValid(R3D_Skeleton skeleton)
{
    return (skeleton.skinTexture > 0);
}

int R3D_GetSkeletonBoneIndex(R3D_Skeleton skeleton, const char* boneName)
{
    for (int i = 0; i < skeleton.boneCount; i++)
    {
        if (strcmp(skeleton.bones[i].name, boneName) == 0)
        {
            return i;
        }
    }
    return -1;
}

R3D_BoneInfo* R3D_GetSkeletonBone(R3D_Skeleton skeleton, const char* boneName)
{
    for (int i = 0; i < skeleton.boneCount; i++)
    {
        if (strcmp(skeleton.bones[i].name, boneName) == 0)
        {
            return &skeleton.bones[i];
        }
    }
    return NULL;
}
