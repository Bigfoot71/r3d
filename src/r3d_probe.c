/* r3d_probe.c -- R3D Probe Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_probe.h>
#include <r3d_config.h>
#include <raymath.h>

#include "./common/r3d_helper.h"
#include "./modules/r3d_probe.h"

// ========================================
// PUBLIC API
// ========================================

R3D_Probe R3D_LoadProbe(R3D_AmbientFlags flags, Vector3 position, Vector3 size)
{
    if (!R3D_BIT_ANY(flags, R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION))
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to load probe, the flags don't select any component");
        return (R3D_Probe) {0};
    }

    uint32_t handle = r3d_probe_create(flags);
    if (handle == 0) return (R3D_Probe) {0};

    R3D_Probe probe = {
        .flags         = flags,
        .handle        = handle,
        .position      = position,
        .rotation      = QuaternionIdentity(),
        .size          = size,
        .blend         = 0.5f,
        .energy        = 1.0f,
        .nearPlane     = 0.05f,
        .farPlane      = 1000.0f,
        .cullMask      = R3D_LAYER_ALL,
        .bounces       = 1,
        .boxProjection = true,
        .interior      = false,
        .shadows       = true,
    };

    R3D_TRACELOG(LOG_INFO, "Probe loaded successfully (illumination: %s | reflection: %s)",
        R3D_BIT_ANY(flags, R3D_AMBIENT_ILLUMINATION) ? "yes" : "no",
        R3D_BIT_ANY(flags, R3D_AMBIENT_REFLECTION) ? "yes" : "no"
    );

    return probe;
}

void R3D_UnloadProbe(R3D_Probe probe)
{
    if (!r3d_probe_is_valid(probe.handle)) return;

    r3d_probe_destroy(probe.handle);
    R3D_TRACELOG(LOG_INFO, "Probe unloaded successfully");
}

bool R3D_IsProbeValid(R3D_Probe probe)
{
    return r3d_probe_is_valid(probe.handle);
}
