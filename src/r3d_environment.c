/* r3d_environment.c -- R3D Environment Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_environment.h>

#include "./modules/r3d_viewport.h"

// ========================================
// PUBLIC API
// ========================================

R3D_Environment* R3D_GetEnvironment(R3D_Viewport* viewport)
{
    return &R3D_VIEWPORT(viewport)->environment;
}

void R3D_SetEnvironment(R3D_Viewport* viewport, const R3D_Environment* env)
{
    if (env == NULL) return;
    R3D_VIEWPORT(viewport)->environment = *env;
}

#define ENV_ACCESSORS(Name, Type, field)                                \
    Type R3D_Get##Name(const R3D_Viewport* viewport)                    \
    {                                                                   \
        return R3D_VIEWPORT(viewport)->environment.field;               \
    }                                                                   \
    void R3D_Set##Name(R3D_Viewport* viewport, Type field)              \
    {                                                                   \
        R3D_VIEWPORT(viewport)->environment.field = field;              \
    }

ENV_ACCESSORS(Background, R3D_EnvBackground, background)
ENV_ACCESSORS(Ambient, R3D_EnvAmbient, ambient)
ENV_ACCESSORS(SSAO, R3D_EnvSSAO, ssao)
ENV_ACCESSORS(SSIL, R3D_EnvSSIL, ssil)
ENV_ACCESSORS(SSGI, R3D_EnvSSGI, ssgi)
ENV_ACCESSORS(SSR, R3D_EnvSSR, ssr)
ENV_ACCESSORS(Fog, R3D_EnvFog, fog)
ENV_ACCESSORS(VolumetricFog, R3D_EnvVolumetricFog, volumetricFog)
ENV_ACCESSORS(DoF, R3D_EnvDoF, dof)
ENV_ACCESSORS(Bloom, R3D_EnvBloom, bloom)
ENV_ACCESSORS(AutoExposure, R3D_EnvAutoExposure, autoExposure)
ENV_ACCESSORS(Tonemap, R3D_EnvTonemap, tonemap)
ENV_ACCESSORS(ColorGrading, R3D_EnvColorGrading, colorGrading)
