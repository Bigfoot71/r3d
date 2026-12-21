/* r3d_light.c -- Internal R3D light module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_light.h"

#include <r3d/r3d_frustum.h>
#include <r3d_config.h>
#include <raymath.h>
#include <stdint.h>
#include <string.h>
#include <float.h>

#include "../common/r3d_helper.h"
#include "../common/r3d_math.h"
#include "../r3d_core_state.h"
#include "./r3d_cluster.h"
#include "./r3d_shadow.h"

// ========================================
// CONSTANTS
// ========================================

#define LIGHT_TEXELS 4  //< Texels per light in the cluster data

// ========================================
// MODULE STATE
// ========================================

struct r3d_light R3D_MOD_LIGHT;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static r3d_light_volume_t light_spot_volume(Vector3 pos, Vector3 dir, float range, float outerCos)
{
    r3d_light_volume_t volume = {0};

    float tanTheta2 = (1.0f - outerCos * outerCos) / (outerCos * outerCos);

    if (outerCos >= 0.70710678f)
    {
        volume.radius = range * (1.0f + tanTheta2) * 0.5f;
        volume.center = Vector3Add(pos, Vector3Scale(dir, volume.radius));
    }
    else
    {
        volume.radius = range * sqrtf(tanTheta2);
        volume.center = Vector3Add(pos, Vector3Scale(dir, range));
    }

    return volume;
}

/* Group of a light in the GPU order, see r3d_light_counts_t */
static int light_gpu_group(const r3d_light_data_t* light)
{
    return ((light->type != R3D_LIGHT_DIR) ? 2 : 0) + ((light->shadow >= 0) ? 1 : 0);
}

/*
 * Light texels:
 *   0: position.xyz, range
 *   1: direction.xyz, falloff
 *   2: color * energy, specular
 *   3: cone scale, cone offset, fog energy, shadow texel (-1 if none)
 * The shadow texels come after all the lights, see r3d_shadow_write_texels()
 */
static void light_gpu_write(int index, const r3d_light_data_t* light, int* shadowTexel)
{
    // Spot cone factor as 'theta * scale + offset', omni lights always get 1
    float coneScale = 0.0f, coneOffset = 1.0f;
    if (light->type == R3D_LIGHT_SPOT)
    {
        coneScale = 1.0f / R3D_MAX(light->innerCutOff - light->outerCutOff, 1e-4f);
        coneOffset = -light->outerCutOff * coneScale;
    }

    int shadow = -1;
    if (light->shadow >= 0)
    {
        int count = r3d_shadow_texel_count(light->shadow);
        shadow = *shadowTexel;
        r3d_shadow_write_texels(light->shadow, r3d_cluster_data(shadow, count));
        *shadowTexel += count;
    }

    const float texels[16] = {
        light->position.x, light->position.y, light->position.z, light->range,
        light->direction.x, light->direction.y, light->direction.z, light->falloff,
        light->color.x * light->energy, light->color.y * light->energy, light->color.z * light->energy, light->specular,
        coneScale, coneOffset, light->fogEnergy, (float)shadow,
    };
    memcpy(r3d_cluster_data(index * LIGHT_TEXELS, LIGHT_TEXELS), texels, sizeof(texels));
}

static bool light_check_shadow_validity(const R3D_Light* light, const R3D_ShadowMap* map)
{
    const char* mType = r3d_light_type_name(map->type);

    if (!r3d_shadow_is_valid(map->handle, map->type))
    {
        R3D_TRACELOG(LOG_WARNING, "Invalid pushed shadow map (type: %s | handle: %u)", mType, map->handle);
        return false;
    }

    if (map->type != light->type)
    {
        const char* lType = r3d_light_type_name(light->type);
        R3D_TRACELOG(LOG_WARNING, "Incompatible pushed shadow map (type: %s) with given light (type: %s)", mType, lType);
        return false;
    }

    return true;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_light_init(void)
{
    memset(&R3D_MOD_LIGHT, 0, sizeof(R3D_MOD_LIGHT));

    return true;
}

void r3d_light_quit(void)
{
    R3D_ARRAY_FREE(R3D_MOD_LIGHT.lights);
    R3D_ARRAY_FREE(R3D_MOD_LIGHT.sorted);
}

void r3d_light_push(const R3D_Light* light, const R3D_ShadowMap* map, bool updateShadow)
{
    bool dir = (light->type == R3D_LIGHT_DIR);

    // Directional lights only need a range for their shadow
    if (light->range <= 0.0f)
    {
        if (!dir) return;
        map = NULL;
    }

    r3d_light_data_t data = {
        .volume    = {.center = light->position, .radius = dir ? FLT_MAX : light->range},
        .color     = r3d_color_srgb_to_linear_vec3(light->color),
        .position  = light->position,
        .energy    = light->energy,
        .specular  = light->specular,
        .range     = light->range,
        .falloff   = R3D_MAX(light->falloff, 1e-4f),
        .fogEnergy = light->fogEnergy,
        .shadow    = -1,
        .type      = light->type,
    };

    if (light->type != R3D_LIGHT_OMNI)
    {
        data.direction = Vector3Normalize(light->direction);
    }

    if (light->type == R3D_LIGHT_SPOT)
    {
        data.innerCutOff = cosf(light->innerCutOff * DEG2RAD);
        data.outerCutOff = cosf(light->outerCutOff * DEG2RAD);
        data.volume = light_spot_volume(data.position, data.direction, data.range, data.outerCutOff);
    }

    if (map != NULL && light_check_shadow_validity(light, map))
    {
        data.shadow = r3d_shadow_push(light, map, updateShadow);
    }

    R3D_ARRAY_PUSH(R3D_MOD_LIGHT.lights, data);
}

void r3d_light_clear(void)
{
    R3D_MOD_LIGHT.lights.count = 0;
    R3D_MOD_LIGHT.counts = (r3d_light_counts_t) {0};
}

void r3d_light_prepare(void)
{
    int count = (int)R3D_MOD_LIGHT.lights.count;

    // Every light needs its texels, shadows are the worst case
    int maxLights = r3d_cluster_data_max_size() / (LIGHT_TEXELS + R3D_SHADOW_MAX_TEXELS);
    if (count > maxLights)
    {
        R3D_TRACELOG(LOG_WARNING, "Too many lights (%d), only %d are rendered", count, maxLights);
        count = maxLights;
    }

    /* --- Stable sort by GPU group --- */

    int groupSize[4] = {0};
    for (int i = 0; i < count; i++)
    {
        groupSize[light_gpu_group(&R3D_MOD_LIGHT.lights.data[i])]++;
    }

    int groupStart[4] = {0};
    for (int g = 1; g < 4; g++) groupStart[g] = groupStart[g - 1] + groupSize[g - 1];

    R3D_ARRAY_RESERVE(R3D_MOD_LIGHT.sorted, count);
    R3D_MOD_LIGHT.sorted.count = count;
    for (int i = 0; i < count; i++)
    {
        const r3d_light_data_t* light = &R3D_MOD_LIGHT.lights.data[i];
        R3D_MOD_LIGHT.sorted.data[groupStart[light_gpu_group(light)]++] = *light;
    }

    r3d_light_data_array_t unsorted = R3D_MOD_LIGHT.lights;
    R3D_MOD_LIGHT.lights = R3D_MOD_LIGHT.sorted;
    R3D_MOD_LIGHT.sorted = unsorted;

    r3d_light_counts_t* counts = &R3D_MOD_LIGHT.counts;
    counts->dir = groupSize[0] + groupSize[1];
    counts->dirShadowed = groupSize[1];
    counts->local = groupSize[2] + groupSize[3];
    counts->localShadowed = groupSize[3];
    counts->fog = false;

    for (int i = 0; i < count; i++)
    {
        counts->fog |= (R3D_MOD_LIGHT.lights.data[i].fogEnergy != 0.0f);
    }

    r3d_light_write();
}

void r3d_light_write(void)
{
    int count = R3D_MOD_LIGHT.counts.dir + R3D_MOD_LIGHT.counts.local;
    int shadowTexel = count * LIGHT_TEXELS;

    for (int i = 0; i < count; i++)
    {
        light_gpu_write(i, &R3D_MOD_LIGHT.lights.data[i], &shadowTexel);
    }
}

const r3d_light_data_t* r3d_light_get(int index)
{
    return &R3D_MOD_LIGHT.lights.data[index];
}

const char* r3d_light_type_name(R3D_LightType type)
{
    switch (type)
    {
    case R3D_LIGHT_DIR:  return "Directional";
    case R3D_LIGHT_SPOT: return "Spot";
    case R3D_LIGHT_OMNI: return "Omni";
    default: break;
    }
    return NULL;
}
