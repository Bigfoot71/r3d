/* r3d_pass.c -- Common R3D Passes
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_pass.h"
#include <r3d_config.h>
#include <raymath.h>
#include <glad.h>

#include "../r3d_core_state.h"

#include "../common/r3d_helper.h"

#include "../modules/r3d_pipeline.h"
#include "../modules/r3d_geometry.h"
#include "../modules/r3d_shader.h"
#include "../modules/r3d_ibl.h"

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static void prepare_irradiance(int layerMap, GLuint srcCubemap, int srcSize)
{
    Matrix matProj = MatrixPerspective(90.0 * DEG2RAD, 1.0, 0.1, 10.0);

    // First source level not larger than the requested integration size
    int maxSize = R3D_HINT(R3D_HINT_IBL_IRRADIANCE_QUALITY);
    int level = 0, levelSize = srcSize;
    while (levelSize > maxSize && levelSize > 1)
    {
        levelSize >>= 1;
        level++;
    }

    R3D_SHADER_USE(prepare.cubemapIrradiance);
    r3d_pipeline_apply(&(r3d_pipeline_t) {0});

    R3D_SHADER_BIND_SAMPLER(prepare.cubemapIrradiance, uSourceTex, srcCubemap);

    R3D_SHADER_SET_FLOAT(prepare.cubemapIrradiance, uSourceLevel, (float)level);
    R3D_SHADER_SET_INT(prepare.cubemapIrradiance, uSourceLevelSize, levelSize);
    R3D_SHADER_SET_MAT4(prepare.cubemapIrradiance, uMatProj, matProj);

    for (int i = 0; i < 6; i++)
    {
        r3d_ibl_bind_fbo(R3D_IBL_MAP_IRRADIANCE, layerMap, i, 0);
        R3D_SHADER_SET_MAT4(prepare.cubemapIrradiance, uMatView, R3D.matCubeViews[i]);
        R3D_GEOMETRY_CUBE();
    }
}

static void prepare_prefilter(int layerMap, GLuint srcCubemap, int srcSize)
{
    Matrix matProj = MatrixPerspective(90.0 * DEG2RAD, 1.0, 0.1, 10.0);
    int srcNumLevels = r3d_get_mip_levels_1d(srcSize);

    R3D_SHADER_USE(prepare.cubemapPrefilter);
    r3d_pipeline_apply(&(r3d_pipeline_t) {0});

    R3D_SHADER_BIND_SAMPLER(prepare.cubemapPrefilter, uSourceTex, srcCubemap);

    R3D_SHADER_SET_FLOAT(prepare.cubemapPrefilter, uSourceNumLevels, (float)srcNumLevels);
    R3D_SHADER_SET_FLOAT(prepare.cubemapPrefilter, uSourceFaceSize, (float)srcSize);
    R3D_SHADER_SET_INT(prepare.cubemapPrefilter, uSampleCount, R3D_HINT(R3D_HINT_IBL_PREFILTER_SAMPLES));
    R3D_SHADER_SET_MAT4(prepare.cubemapPrefilter, uMatProj, matProj);

    int numLevels = r3d_ibl_levels(R3D_IBL_MAP_PREFILTER);

    for (int mip = 0; mip < numLevels; mip++)
    {
        float roughness = (float)mip / (float)(numLevels - 1);
        R3D_SHADER_SET_FLOAT(prepare.cubemapPrefilter, uRoughness, roughness);

        for (int i = 0; i < 6; i++)
        {
            r3d_ibl_bind_fbo(R3D_IBL_MAP_PREFILTER, layerMap, i, mip);
            R3D_SHADER_SET_MAT4(prepare.cubemapPrefilter, uMatView, R3D.matCubeViews[i]);
            R3D_GEOMETRY_CUBE();
        }
    }
}

// ========================================
// COMMON ENVIRONMENT GENERATION
// ========================================

void r3d_pass_prepare_ambient_map(R3D_AmbientMap map, GLuint srcCubemap, int srcSize)
{
    if (map.irradiance > 0) prepare_irradiance((int)map.irradiance - 1, srcCubemap, srcSize);
    if (map.prefilter > 0) prepare_prefilter((int)map.prefilter - 1, srcCubemap, srcSize);
}
