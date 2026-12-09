/* r3d_cubemap.c -- R3D Cubemap Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_cubemap.h>
#include <r3d/r3d_sky.h>
#include <raymath.h>
#include <stddef.h>
#include <glad.h>

#include "./modules/r3d_framebuffer.h"
#include "./modules/r3d_pipeline.h"
#include "./modules/r3d_geometry.h"
#include "./modules/r3d_shader.h"
#include "./r3d_core_state.h"

// ========================================
// EXTERNAL FUNCTIONS
// ========================================

R3D_Cubemap r3d_cubemap_allocate(int size);
void r3d_cubemap_gen_mipmap(const R3D_Cubemap* cubemap);
void r3d_cubemap_bind_face(const R3D_Cubemap* cubemap, int face);

// ========================================
// PUBLIC API
// ========================================

R3D_Cubemap R3D_GenProceduralSky(int size, R3D_ProceduralSky params)
{
    R3D_Cubemap cubemap = r3d_cubemap_allocate(size);
    R3D_UpdateProceduralSky(&cubemap, params);
    return cubemap;
}

R3D_Cubemap R3D_GenCustomSky(int size, R3D_SkyShader* shader)
{
    R3D_Cubemap cubemap = r3d_cubemap_allocate(size);
    R3D_UpdateCustomSky(&cubemap, shader);
    return cubemap;
}

void R3D_UpdateProceduralSky(R3D_Cubemap* cubemap, R3D_ProceduralSky params)
{
    r3d_pipeline_invalidate();
    r3d_framebuffer_save_state();

    Matrix matProj = MatrixPerspective(90.0 * DEG2RAD, 1.0, 0.1, 10.0);

    R3D_SHADER_USE(prepare.cubemapProceduralSky);
    r3d_pipeline_apply(&(r3d_pipeline_t) {0});
    r3d_geometry_bind();

    R3D_SHADER_SET_MAT4(prepare.cubemapProceduralSky, uMatProj, matProj);
    R3D_SHADER_SET_COL3(prepare.cubemapProceduralSky, uSkyTopColor, params.skyTopColor);
    R3D_SHADER_SET_COL3(prepare.cubemapProceduralSky, uSkyHorizonColor, params.skyHorizonColor);
    R3D_SHADER_SET_FLOAT(prepare.cubemapProceduralSky, uSkyHorizonCurve, params.skyHorizonCurve);
    R3D_SHADER_SET_FLOAT(prepare.cubemapProceduralSky, uSkyEnergy, params.skyEnergy);
    R3D_SHADER_SET_COL3(prepare.cubemapProceduralSky, uGroundBottomColor, params.groundBottomColor);
    R3D_SHADER_SET_COL3(prepare.cubemapProceduralSky, uGroundHorizonColor, params.groundHorizonColor);
    R3D_SHADER_SET_FLOAT(prepare.cubemapProceduralSky, uGroundHorizonCurve, params.groundHorizonCurve);
    R3D_SHADER_SET_FLOAT(prepare.cubemapProceduralSky, uGroundEnergy, params.groundEnergy);
    R3D_SHADER_SET_VEC3(prepare.cubemapProceduralSky, uSunDirection, Vector3Normalize(Vector3Negate(params.sunDirection)));
    R3D_SHADER_SET_COL3(prepare.cubemapProceduralSky, uSunColor, params.sunColor);
    R3D_SHADER_SET_FLOAT(prepare.cubemapProceduralSky, uSunSize, params.sunSize);
    R3D_SHADER_SET_FLOAT(prepare.cubemapProceduralSky, uSunCurve, params.sunCurve);
    R3D_SHADER_SET_FLOAT(prepare.cubemapProceduralSky, uSunEnergy, params.sunEnergy);

    for (int i = 0; i < 6; i++)
    {
        r3d_cubemap_bind_face(cubemap, i);
        R3D_SHADER_SET_MAT4(prepare.cubemapProceduralSky, uMatView, R3D.matCubeViews[i]);
        R3D_GEOMETRY_CUBE();
    }

    r3d_cubemap_gen_mipmap(cubemap);

    r3d_shader_invalidate_cache();
    glBindVertexArray(0);

    r3d_framebuffer_restore_state();
    r3d_pipeline_reset();
}

void R3D_UpdateCustomSky(R3D_Cubemap* cubemap, R3D_SkyShader* shader)
{
    if (shader == NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to generate custom sky; The sky shader is NULL");
        return;
    }

    if (!R3D_SHADER_USE_CUSTOM(shader, prepare.cubemapCustomSky)) return;

    r3d_pipeline_invalidate();
    r3d_framebuffer_save_state();

    Matrix matProj = MatrixPerspective(90.0 * DEG2RAD, 1.0, 0.1, 10.0);
    r3d_pipeline_apply(&(r3d_pipeline_t) {0});
    r3d_geometry_bind();

    R3D_SHADER_SET_MAT4_CUSTOM(shader, prepare.cubemapCustomSky, uMatProj, matProj);

    for (int i = 0; i < 6; i++)
    {
        r3d_cubemap_bind_face(cubemap, i);
        R3D_SHADER_SET_MAT4_CUSTOM(shader, prepare.cubemapCustomSky, uMatView, R3D.matCubeViews[i]);
        R3D_GEOMETRY_CUBE();
    }

    r3d_cubemap_gen_mipmap(cubemap);

    r3d_shader_invalidate_cache();
    glBindVertexArray(0);

    r3d_framebuffer_restore_state();
    r3d_pipeline_reset();
}
