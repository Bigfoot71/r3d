/* r3d_animation.c -- R3D Animation Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_model_data.h>
#include <r3d/r3d_animation.h>
#include <r3d_config.h>
#include <raymath.h>
#include <string.h>
#include <glad.h>

#include "./modules/r3d_loader.h"
#include "./common/r3d_helper.h"

// ========================================
// INTERNAL FUNCTIONS
// ========================================

/* Takes the animations of the model data, and releases the rest */
static R3D_AnimationLib take_animation_lib(R3D_ModelData modelData, const char* name)
{
    R3D_AnimationLib animLib = modelData.animLib;
    modelData.animLib = (R3D_AnimationLib) {0};
    R3D_UnloadModelData(modelData);

    if (animLib.count > 0) R3D_TRACELOG(LOG_INFO, "Animation library loaded successfully (%d animations): '%s'", animLib.count, name);
    else R3D_TRACELOG(LOG_WARNING, "Failed to load animation library: '%s'", name);

    return animLib;
}

static R3D_AnimationTrack copy_track(const R3D_AnimationTrack* src, size_t valueSize)
{
    R3D_AnimationTrack track = {0};
    if (src->count <= 0) return track;

    float* times = r3d_zalloc(src->count * sizeof(float));
    void* values = r3d_zalloc(src->count * valueSize);
    memcpy(times, src->times, src->count * sizeof(float));
    memcpy(values, src->values, src->count * valueSize);

    track.times = times;
    track.values = values;
    track.count = src->count;

    return track;
}

// ========================================
// PUBLIC API
// ========================================

R3D_AnimationLib R3D_LoadAnimationLib(const char* fileName)
{
    R3D_ModelData modelData;
    r3d_loader_load(&modelData, fileName, 0, false);
    return take_animation_lib(modelData, fileName ? fileName : "");
}

R3D_AnimationLib R3D_LoadAnimationLibFromMemory(const char* fileType, const void* fileData, int dataSize)
{
    R3D_ModelData modelData;
    r3d_loader_load_from_memory(&modelData, fileType, fileData, dataSize, 0, false);
    return take_animation_lib(modelData, "memory data");
}

R3D_AnimationLib R3D_LoadAnimationLibFromData(R3D_ModelData modelData)
{
    R3D_AnimationLib animLib = {0};
    if (modelData.animLib.count == 0) return animLib;

    animLib.count = modelData.animLib.count;
    animLib.animations = r3d_zalloc(animLib.count * sizeof(R3D_Animation));

    for (int i = 0; i < animLib.count; i++)
    {
        const R3D_Animation* src = &modelData.animLib.animations[i];
        R3D_Animation* dst = &animLib.animations[i];
        *dst = *src;
        dst->channels = r3d_zalloc(R3D_MAX(src->channelCount, 1) * sizeof(R3D_AnimationChannel));

        for (int j = 0; j < src->channelCount; j++)
        {
            dst->channels[j] = (R3D_AnimationChannel) {
                .translation = copy_track(&src->channels[j].translation, sizeof(Vector3)),
                .rotation    = copy_track(&src->channels[j].rotation, sizeof(Quaternion)),
                .scale       = copy_track(&src->channels[j].scale, sizeof(Vector3)),
                .boneIndex   = src->channels[j].boneIndex,
            };
        }
    }

    return animLib;
}

void R3D_UnloadAnimationLib(R3D_AnimationLib animLib)
{
    if (!animLib.animations) return;

    for (int i = 0; i < animLib.count; ++i)
    {
        R3D_Animation* anim = &animLib.animations[i];

        for (int j = 0; j < anim->channelCount; ++j)
        {
            R3D_AnimationChannel* channel = &anim->channels[j];

            r3d_free((void*)channel->translation.times);
            r3d_free((void*)channel->translation.values);

            r3d_free((void*)channel->rotation.times);
            r3d_free((void*)channel->rotation.values);

            r3d_free((void*)channel->scale.times);
            r3d_free((void*)channel->scale.values);
        }

        r3d_free(anim->channels);
    }

    r3d_free(animLib.animations);
}

int R3D_GetAnimationIndex(R3D_AnimationLib animLib, const char* name)
{
    for (int i = 0; i < animLib.count; i++)
    {
        if (strcmp(animLib.animations[i].name, name) == 0)
        {
            return i;
        }
    }
    return -1;
}

R3D_Animation* R3D_GetAnimation(R3D_AnimationLib animLib, const char* name)
{
    int index = R3D_GetAnimationIndex(animLib, name);
    if (index < 0) return NULL;

    return &animLib.animations[index];
}
