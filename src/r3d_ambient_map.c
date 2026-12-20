/* r3d_ambient_map.c -- R3D Ambient Map Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_ambient_map.h>
#include <r3d/r3d_cubemap.h>
#include <r3d_config.h>
#include <raymath.h>
#include <stddef.h>
#include <glad.h>

#include "./common/r3d_helper.h"
#include "./common/r3d_pass.h"

#include "./modules/r3d_framebuffer.h"
#include "./modules/r3d_pipeline.h"
#include "./modules/r3d_geometry.h"
#include "./modules/r3d_shader.h"
#include "./modules/r3d_ibl.h"

// ========================================
// PUBLIC API
// ========================================

R3D_AmbientMap R3D_LoadAmbientMap(const char* fileName, R3D_CubemapLayout layout, R3D_AmbientFlags flags)
{
    Image image = LoadImage(fileName);
    R3D_AmbientMap ambientMap = R3D_LoadAmbientMapFromImage(image, layout, flags);
    UnloadImage(image);

    return ambientMap;
}

R3D_AmbientMap R3D_LoadAmbientMapFromImage(Image image, R3D_CubemapLayout layout, R3D_AmbientFlags flags)
{
    R3D_AmbientMap ambientMap = {0};

    if (image.width <= 0 || image.height <= 0)
    {
        R3D_TRACELOG(LOG_WARNING, "Invalid image for ambient map (width=%d, height=%d)", image.width, image.height);
        return ambientMap;
    }

    R3D_Cubemap cubemap = R3D_LoadCubemapFromImage(image, layout);
    ambientMap = R3D_GenAmbientMap(cubemap, flags);
    R3D_UnloadCubemap(cubemap);

    bool hasIrradiance = !!ambientMap.irradiance;
    bool hasPrefilter  = !!ambientMap.prefilter;

    if (hasIrradiance || hasPrefilter)
    {
        R3D_TRACELOG(LOG_INFO, "Ambient map loaded (irradiance: %s | reflection: %s)",
            hasIrradiance ? "yes" : "no", hasPrefilter ? "yes" : "no"
        );
    }

    return ambientMap;
}

R3D_AmbientMap R3D_GenAmbientMap(R3D_Cubemap cubemap, R3D_AmbientFlags flags)
{
    R3D_AmbientMap ambientMap = r3d_ibl_acquire(flags);
    if (ambientMap.flags == 0) return ambientMap;

    R3D_UpdateAmbientMap(ambientMap, cubemap);
    return ambientMap;
}

void R3D_UnloadAmbientMap(R3D_AmbientMap ambientMap)
{
    r3d_ibl_release(ambientMap);
}

void R3D_UpdateAmbientMap(R3D_AmbientMap ambientMap, R3D_Cubemap cubemap)
{
    r3d_pipeline_invalidate();
    r3d_framebuffer_save_state();
    r3d_geometry_bind();

    r3d_pass_prepare_ambient_map(ambientMap, cubemap.texture, cubemap.size);

    r3d_shader_invalidate_cache();
    glBindVertexArray(0);
    r3d_framebuffer_restore_state();
    r3d_pipeline_reset();
}
