/* r3d_probe.h -- R3D Probe Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_PROBE_H
#define R3D_PROBE_H

#include "./r3d_ambient_map.h"
#include "./r3d_platform.h"
#include "./r3d_camera.h"
#include <raylib.h>
#include <stdint.h>

/**
 * @defgroup Probe
 * @{
 */

// ========================================
// ENUM TYPES
// ========================================

/**
 * @brief How the capture of a probe is updated when it is pushed.
 *
 * Whatever the mode, a probe that was never captured is entirely captured first.
 */
typedef enum R3D_ProbeUpdate {
    R3D_PROBE_UPDATE_NONE,      ///< Keeps the last capture.
    R3D_PROBE_UPDATE_FULL,      ///< Captures everything during this frame.
    R3D_PROBE_UPDATE_SLICED,    ///< Spreads the capture over several frames, one face per frame. Once started, it goes on by itself as long as the probe is pushed.
} R3D_ProbeUpdate;

// ========================================
// STRUCT TYPES
// ========================================

/**
 * @brief Captures the light around a point, used as ambient light and reflections inside a box.
 *
 * The box should match the room or the area seen by the probe. Where several boxes overlap
 * the smallest one takes over, so a large probe can cover what is left by more precise ones.
 * Elsewhere, the ambient light of the environment is used.
 */
typedef struct R3D_Probe {
    R3D_AmbientFlags flags;     ///< Captured components, set by R3D_LoadProbe() (read only)
    uint32_t handle;            ///< Internal probe handle (read only)
    Vector3 position;           ///< Center of the box, in world space
    Quaternion rotation;        ///< Orientation of the box (default: identity)
    Vector3 size;               ///< Full size of the box
    Vector3 captureOffset;      ///< Offset from the center to the captured point, in the space of the box (default: zero)
    float blend;                ///< Distance over which the light fades outside of the box (default: 0.5)
    float energy;               ///< Brightness of the light given to the scene, ignored by the captures (default: 1.0)
    float nearPlane;            ///< Nearest distance seen by the capture (default: 0.05)
    float farPlane;             ///< Farthest distance seen by the capture (default: 1000.0)
    R3D_Layer cullMask;         ///< Layers visible to the capture (default: R3D_LAYER_ALL)
    int bounces;                ///< Number of light bounces, each one costs a capture (default: 1)
    bool boxProjection;         ///< Projects the reflections on the box, so that they match the walls of a room (default: true)
    bool interior;              ///< Leaves the background and the ambient map out of the capture (default: false)
    bool shadows;               ///< Includes the shadows in the capture (default: true)
} R3D_Probe;

// ========================================
// PUBLIC API
// ========================================

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Loads a probe, see R3D_Probe for the default values of its other settings.
 *
 * @param flags What the probe captures, a single capture is used for both components.
 * @param position Center of the box, in world space.
 * @param size Full size of the box.
 * @return An invalid probe on failure, see R3D_IsProbeValid(). Probes and ambient maps
 *         share the same limits: 1024 with illumination, 42 with reflections.
 */
R3DAPI R3D_Probe R3D_LoadProbe(R3D_AmbientFlags flags, Vector3 position, Vector3 size);

/**
 * @brief Unloads a probe and its captured data.
 */
R3DAPI void R3D_UnloadProbe(R3D_Probe probe);

/**
 * @brief Returns whether the probe is loaded.
 */
R3DAPI bool R3D_IsProbeValid(R3D_Probe probe);

#ifdef __cplusplus
} // extern "C"
#endif

/** @} */ // end of Probe

#endif // R3D_PROBE_H
