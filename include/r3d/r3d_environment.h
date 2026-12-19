/* r3d_environment.h -- R3D Environment Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_ENVIRONMENT_H
#define R3D_ENVIRONMENT_H

#include "./r3d_ambient_map.h"
#include "./r3d_platform.h"
#include "./r3d_viewport.h"
#include "./r3d_cubemap.h"

/**
 * @defgroup Environment
 * @brief Scene rendering and post-processing configuration.
 *
 * Background, ambient light and visual effects of a viewport: skybox, SSAO, SSGI, SSR,
 * fog, volumetric fog, depth of field, bloom, auto exposure, tone mapping and color grading.
 *
 * Each viewport has its own environment, so two views can render with different
 * effects. Functions take the viewport, NULL being the default one.
 *
 * ## Usage
 *
 * ```c
 * // Direct access
 * R3D_Environment* env = R3D_GetEnvironment(NULL);
 * env->bloom.intensity = 0.8f;
 *
 * // One effect at a time
 * R3D_EnvSSAO ssao = R3D_ENV_SSAO_BASE;
 * ssao.enabled = true;
 * R3D_SetSSAO(NULL, ssao);
 *
 * // Whole environment, here shared by a second viewport
 * R3D_SetEnvironment(viewport, R3D_GetEnvironment(NULL));
 * ```
 *
 * @{
 */

// ========================================
// CONSTANTS
// ========================================

/** @brief Default background: gray color, no sky. */
#define R3D_ENV_BACKGROUND_BASE                         \
    R3D_LITERAL(R3D_EnvBackground) {                    \
        .color    = GRAY,                               \
        .energy   = 1.0f,                               \
        .skyBlur  = 0.0f,                               \
        .sky      = {0},                                \
        .rotation = {0.0f, 0.0f, 0.0f, 1.0f},           \
    }

/** @brief Default ambient light: black, no ambient map. */
#define R3D_ENV_AMBIENT_BASE                            \
    R3D_LITERAL(R3D_EnvAmbient) {                       \
        .color  = BLACK,                                \
        .energy = 1.0f,                                 \
        .map    = {0},                                  \
    }

/** @brief Default SSAO settings, disabled. */
#define R3D_ENV_SSAO_BASE                               \
    R3D_LITERAL(R3D_EnvSSAO) {                          \
        .sliceCount       = 4,                          \
        .stepCount        = 3,                          \
        .radius           = 1.0f,                       \
        .thinCompensation = 0.0f,                       \
        .intensity        = 1.0f,                       \
        .power            = 1.0f,                       \
        .denoisePasses    = 2,                          \
        .enabled          = false,                      \
    }

/** @brief Default SSGI settings, disabled. */
#define R3D_ENV_SSGI_BASE                               \
    R3D_LITERAL(R3D_EnvSSGI) {                          \
        .sliceCount      = 4,                           \
        .edgeFade        = 0.1f,                        \
        .distanceFalloff = 1.0f,                        \
        .normalRejection = 0.0f,                        \
        .intensity       = 1.0f,                        \
        .aoIntensity     = 1.0f,                        \
        .aoPower         = 1.0f,                        \
        .blurPasses      = 4,                           \
        .enabled         = false,                       \
    }

/** @brief Default SSR settings, disabled. */
#define R3D_ENV_SSR_BASE                                \
    R3D_LITERAL(R3D_EnvSSR) {                           \
        .maxIterations = 64,                            \
        .thickness     = 0.5f,                          \
        .edgeFade      = 0.25f,                         \
        .enabled       = false,                         \
    }

/** @brief Default fog settings, disabled. */
#define R3D_ENV_FOG_BASE                                \
    R3D_LITERAL(R3D_EnvFog) {                           \
        .mode      = R3D_FOG_DISABLED,                  \
        .color     = WHITE,                             \
        .start     = 1.0f,                              \
        .end       = 50.0f,                             \
        .density   = 0.05f,                             \
        .skyAffect = 0.5f,                              \
    }

/** @brief Default volumetric fog settings, disabled. */
#define R3D_ENV_VOLUMETRIC_FOG_BASE                     \
    R3D_LITERAL(R3D_EnvVolumetricFog) {                 \
        .scatteringDensity = 0.01f,                     \
        .absorptionDensity = 0.03f,                     \
        .scatteringColor   = WHITE,                     \
        .anisotropy        = 0.5f,                      \
        .emissionColor     = WHITE,                     \
        .emissionEnergy    = 0.0f,                      \
        .skyAffect         = 0.5f,                      \
        .length            = 50.0f,                     \
        .stepSize          = 1.0f,                      \
        .enabled           = false,                     \
    }

/** @brief Default depth of field settings, disabled. */
#define R3D_ENV_DOF_BASE                                \
    R3D_LITERAL(R3D_EnvDoF) {                           \
        .mode        = R3D_DOF_DISABLED,                \
        .focusPoint  = 10.0f,                           \
        .focusScale  = 1.0f,                            \
        .nearScale   = 1.0f,                            \
        .maxBlurSize = 20.0f,                           \
    }

/** @brief Default bloom settings, disabled. */
#define R3D_ENV_BLOOM_BASE                              \
    R3D_LITERAL(R3D_EnvBloom) {                         \
        .mode          = R3D_BLOOM_DISABLED,            \
        .intensity     = 0.25f,                         \
        .radius        = 0.25f,                         \
        .scatter       = 0.5f,                          \
        .threshold     = 0.0f,                          \
        .softThreshold = 0.5f,                          \
    }

/** @brief Default auto exposure settings, disabled. */
#define R3D_ENV_AUTO_EXPOSURE_BASE                      \
    R3D_LITERAL(R3D_EnvAutoExposure) {                  \
        .minEV                = -1.0f,                  \
        .maxEV                =  1.0f,                  \
        .exposureCompensation = 0.0f,                   \
        .adaptationToBright   = 0.5f,                   \
        .adaptationToDark     = 1.0f,                   \
        .enabled              = false,                  \
    }

/** @brief Default tone mapping: linear, exposure 1. */
#define R3D_ENV_TONEMAP_BASE                            \
    R3D_LITERAL(R3D_EnvTonemap) {                       \
        .mode     = R3D_TONEMAP_LINEAR,                 \
        .exposure = 1.0f,                               \
        .white    = 1.0f,                               \
    }

/** @brief Default color grading: neutral. */
#define R3D_ENV_COLOR_GRADING_BASE                      \
    R3D_LITERAL(R3D_EnvColorGrading) {                  \
        .brightness = 1.0f,                             \
        .contrast   = 1.0f,                             \
        .saturation = 1.0f,                             \
    }

/**
 * @brief Default environment configuration.
 *
 * Every effect at its default value, used by new viewports.
 * Use this as a starting point for custom configurations.
 */
#define R3D_ENVIRONMENT_BASE                            \
    R3D_LITERAL(R3D_Environment) {                      \
        .background    = R3D_ENV_BACKGROUND_BASE,       \
        .ambient       = R3D_ENV_AMBIENT_BASE,          \
        .ssao          = R3D_ENV_SSAO_BASE,             \
        .ssgi          = R3D_ENV_SSGI_BASE,             \
        .ssr           = R3D_ENV_SSR_BASE,              \
        .fog           = R3D_ENV_FOG_BASE,              \
        .volumetricFog = R3D_ENV_VOLUMETRIC_FOG_BASE,   \
        .dof           = R3D_ENV_DOF_BASE,              \
        .bloom         = R3D_ENV_BLOOM_BASE,            \
        .autoExposure  = R3D_ENV_AUTO_EXPOSURE_BASE,    \
        .tonemap       = R3D_ENV_TONEMAP_BASE,          \
        .colorGrading  = R3D_ENV_COLOR_GRADING_BASE,    \
    }

// ========================================
// ENUMS TYPES
// ========================================

/**
 * @brief How the bloom glow is blended with the scene.
 */
typedef enum R3D_Bloom {
    R3D_BLOOM_DISABLED,     ///< No bloom effect applied
    R3D_BLOOM_MIX,          ///< Linear interpolation blend between scene and bloom
    R3D_BLOOM_ADDITIVE,     ///< Additive blending, intensifying bright regions
    R3D_BLOOM_SCREEN        ///< Screen blending for softer highlight enhancement
} R3D_Bloom;

/**
 * @brief How the fog thickens with distance.
 */
typedef enum R3D_Fog {
    R3D_FOG_DISABLED,       ///< No fog effect
    R3D_FOG_LINEAR,         ///< Linear density increase between start and end distances
    R3D_FOG_EXP2,           ///< Exponential squared density (exp2), more realistic
    R3D_FOG_EXP             ///< Simple exponential density increase
} R3D_Fog;

/**
 * @brief Depth of field modes.
 */
typedef enum R3D_DoF {
    R3D_DOF_DISABLED,       ///< No depth of field effect
    R3D_DOF_ENABLED         ///< Depth of field enabled with focus point and blur
} R3D_DoF;

/**
 * @brief Tone mapping curves.
 */
typedef enum R3D_Tonemap {
    R3D_TONEMAP_LINEAR,     ///< Direct linear mapping (no compression)
    R3D_TONEMAP_REINHARD,   ///< Reinhard operator, balanced HDR compression
    R3D_TONEMAP_FILMIC,     ///< Film-like response curve
    R3D_TONEMAP_ACES,       ///< Academy Color Encoding System (cinematic standard)
    R3D_TONEMAP_AGX,        ///< Modern algorithm preserving highlights and shadows
    R3D_TONEMAP_COUNT       ///< Internal: number of tonemap modes
} R3D_Tonemap;

// ========================================
// STRUCT TYPES
// ========================================

/**
 * @brief Background behind the scene: a color or a skybox.
 *
 * @note A transparent background works, but blurring effects like bloom or DoF
 * fade at the edges of objects instead of blending with what is behind.
 */
typedef struct R3D_EnvBackground {
    Color color;            ///< Background color, used when there is no skybox (default: GRAY)
    float energy;           ///< Brightness of the background (default: 1.0)
    float skyBlur;          ///< Blurs the skybox [0-1], cheap (default: 0.0)
    R3D_Cubemap sky;        ///< Skybox, none if zeroed (default: none)
    Quaternion rotation;    ///< Skybox rotation (default: identity)
} R3D_EnvBackground;

/**
 * @brief Ambient light, the base light received everywhere, even in shadow.
 *
 * @note An ambient map generated from the skybox gives much more natural lighting than a plain color.
 */
typedef struct R3D_EnvAmbient {
    Color color;            ///< Ambient color, used when there is no ambient map (default: BLACK)
    float energy;           ///< Brightness of the ambient light (default: 1.0)
    R3D_AmbientMap map;     ///< Lighting and reflections taken from an environment (default: none)
} R3D_EnvAmbient;

/**
 * @brief Screen space ambient occlusion (SSAO).
 *
 * Darkens corners, crevices and contacts between objects, where the ambient light hardly reaches.
 *
 * @note Only the ambient light is darkened, so the effect is subtle in scenes lit mostly by lights.
 */
typedef struct R3D_EnvSSAO {
    int sliceCount;         ///< Directions searched per pixel, more = less noise, slower (default: 4)
    int stepCount;          ///< Samples per direction, more = catches small details, slower (default: 3)
    float radius;           ///< Reach of the occlusion in world units (default: 1.0)
    float thinCompensation; ///< Lightens the occlusion behind thin objects like poles or foliage [0-1] (default: 0.0)
    float intensity;        ///< Strength of the darkening, 0 = none (default: 1.0)
    float power;            ///< Contrast of the occlusion, higher = darker and tighter, but shows more noise (default: 1.0)
    int denoisePasses;      ///< Smoothing passes, more = smoother but blurrier, 0 = none (default: 2)
    bool enabled;           ///< Enables SSAO (default: false)
} R3D_EnvSSAO;

/**
 * @brief Screen space global illumination (SSGI).
 *
 * Light bouncing off visible surfaces onto their surroundings, like a red wall tinting
 * the floor, with the ambient occlusion that goes with it.
 *
 * @note Only what is on screen can bounce light. Can be combined with SSAO for small contact shadows.
 */
typedef struct R3D_EnvSSGI {
    int sliceCount;         ///< Directions searched per pixel, more = less noise, slower (default: 4)
    float edgeFade;         ///< Fades the effect near the screen edges, where light sources leave the screen (default: 0.1)
    float distanceFalloff;  ///< How fast bounced light and occlusion fade with distance, higher = shorter reach (default: 1.0)
    float normalRejection;  ///< Stops light from passing through the back of surfaces, 0 = off, 1 = full (default: 0.0)
    float intensity;        ///< Brightness of the bounced light, dark scenes may need much higher values (default: 1.0)
    float aoIntensity;      ///< Strength of the ambient occlusion, 0 = none (default: 1.0)
    float aoPower;          ///< Contrast of the occlusion, higher = darker and tighter (default: 1.0)
    int blurPasses;         ///< Blur passes [0-8], more = softer, more natural light but blurrier occlusion, 0 = none (default: 4)
    bool enabled;           ///< Enables SSGI (default: false)
} R3D_EnvSSGI;

/**
 * @brief Screen space reflections (SSR).
 *
 * Reflections of the visible scene on smooth surfaces, like wet floors or polished metal.
 *
 * @note Objects off screen or hidden behind others cannot appear in the reflections.
 */
typedef struct R3D_EnvSSR {
    int maxIterations;      ///< Search steps per reflection, more = reaches further, slower (default: 64)
    float thickness;        ///< Assumed thickness of objects, too low leaves holes, too high gives wrong reflections (default: 0.5)
    float edgeFade;         ///< Fades the reflections near the screen edges [0-1] (default: 0.25)
    bool enabled;           ///< Enables SSR (default: false)
} R3D_EnvSSR;

/**
 * @brief Distance fog, objects fade into a color as they get farther.
 */
typedef struct R3D_EnvFog {
    R3D_Fog mode;           ///< How the fog thickens with distance (default: R3D_FOG_DISABLED)
    Color color;            ///< Fog color (default: WHITE)
    float start;            ///< Linear mode: distance where the fog begins (default: 1.0)
    float end;              ///< Linear mode: distance where the fog is full (default: 50.0)
    float density;          ///< Exponential modes: fog thickness (default: 0.05)
    float skyAffect;        ///< How much the fog covers the sky [0-1] (default: 0.5)
} R3D_EnvFog;

/**
 * @brief Volumetric fog, fog lit by the scene lights, showing light shafts.
 *
 * @note More expensive than the distance fog, raise stepSize or lower length to speed it up.
 */
typedef struct R3D_EnvVolumetricFog {
    float scatteringDensity;    ///< Light reflected by the fog, higher = brighter fog and more visible light shafts (default: 0.01)
    float absorptionDensity;    ///< Light absorbed by the fog, higher = darker and thicker fog (default: 0.03)
    Color scatteringColor;      ///< Color of the lit fog (default: WHITE)
    float anisotropy;           ///< 0 = lit evenly, >0 = brighter when looking toward lights, <0 = away from them (default: 0.5)
    Color emissionColor;        ///< Color the fog glows by itself, without lights (default: WHITE)
    float emissionEnergy;       ///< Brightness of that glow, 0 = none (default: 0.0)
    float skyAffect;            ///< How much the fog covers the sky [0-1] (default: 0.5)
    float length;               ///< Distance covered by the fog, in world units (default: 50.0)
    float stepSize;             ///< Distance between samples, smaller = better quality, slower (default: 1.0)
    bool enabled;               ///< Enables the volumetric fog (default: false)
} R3D_EnvVolumetricFog;

/**
 * @brief Depth of field (DoF), blurs what is out of focus, like a camera lens.
 */
typedef struct R3D_EnvDoF {
    R3D_DoF mode;           ///< Enables the depth of field (default: R3D_DOF_DISABLED)
    float focusPoint;       ///< Distance in focus, from the camera (default: 10.0)
    float focusScale;       ///< Depth of the sharp zone, lower = shallower (default: 1.0)
    float nearScale;        ///< Blur in front of the focus, 0 = none, 1 = same as behind (default: 1.0)
    float maxBlurSize;      ///< Maximum blur size, like the lens aperture (default: 20.0)
} R3D_EnvDoF;

/**
 * @brief Bloom, glow around bright areas like lights, emissive objects or the sun.
 *
 * @note Works best with HDR values above 1, like emissive materials with a high energy.
 */
typedef struct R3D_EnvBloom {
    R3D_Bloom mode;         ///< How the glow is blended with the scene (default: R3D_BLOOM_DISABLED)
    float intensity;        ///< Strength of the glow (default: 0.25)
    float radius;           ///< Reach of the widest glow, as a fraction of the image height (default: 0.25)
    float scatter;          ///< Share of the light going to the wide glows [0-1], lower = tighter (default: 0.5)
    float threshold;        ///< Brightness from which areas glow (default: 0.0)
    float softThreshold;    ///< Smoothness of that threshold [0-1] (default: 0.5)
} R3D_EnvBloom;

/**
 * @brief Auto exposure, adjusts the brightness to the scene, like eyes adapting to light or darkness.
 *
 * @note The adaptation is tracked per viewport, render a viewport using it at most once per frame.
 */
typedef struct R3D_EnvAutoExposure {
    float minEV;                ///< Darkest scene brightness compensated, in EV stops (default: -1.0)
    float maxEV;                ///< Brightest scene brightness compensated, in EV stops (default:  1.0)
    float exposureCompensation; ///< Extra brightness in EV stops, +1 = twice as bright (default: 0.0)
    float adaptationToBright;   ///< Time in seconds to adapt to a brighter scene (default: 0.5)
    float adaptationToDark;     ///< Time in seconds to adapt to a darker scene, usually slower (default: 1.0)
    bool enabled;               ///< Enables auto exposure (default: false)
} R3D_EnvAutoExposure;

/**
 * @brief Tone mapping, converts the scene colors to the range the screen can show.
 *
 * @note ACES or AGX are good choices for realistic rendering.
 */
typedef struct R3D_EnvTonemap {
    R3D_Tonemap mode;       ///< Tone mapping curve (default: R3D_TONEMAP_LINEAR)
    float exposure;         ///< Brightness multiplier applied before the curve (default: 1.0)
    float white;            ///< Brightness shown as pure white, unused by AGX (default: 1.0)
} R3D_EnvTonemap;

/**
 * @brief Color grading, final color adjustments applied after all other effects.
 */
typedef struct R3D_EnvColorGrading {
    float brightness;       ///< Overall brightness, 1 = unchanged (default: 1.0)
    float contrast;         ///< Contrast between dark and bright areas, 1 = unchanged (default: 1.0)
    float saturation;       ///< Color intensity, 0 = grayscale, 1 = unchanged (default: 1.0)
} R3D_EnvColorGrading;

/**
 * @brief All the rendering settings of a viewport, start from R3D_ENVIRONMENT_BASE.
 */
typedef struct R3D_Environment {
    R3D_EnvBackground    background;     ///< Background color or skybox
    R3D_EnvAmbient       ambient;        ///< Ambient light
    R3D_EnvSSAO          ssao;           ///< Screen space ambient occlusion
    R3D_EnvSSGI          ssgi;           ///< Screen space global illumination
    R3D_EnvSSR           ssr;            ///< Screen space reflections
    R3D_EnvFog           fog;            ///< Distance fog
    R3D_EnvVolumetricFog volumetricFog;  ///< Volumetric fog
    R3D_EnvDoF           dof;            ///< Depth of field
    R3D_EnvBloom         bloom;          ///< Bloom
    R3D_EnvAutoExposure  autoExposure;   ///< Auto exposure
    R3D_EnvTonemap       tonemap;        ///< Tone mapping
    R3D_EnvColorGrading  colorGrading;   ///< Color grading
} R3D_Environment;

// ========================================
// PUBLIC API
// ========================================

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Returns the environment of a viewport, for direct read/write access.
 *
 * Changes apply to the next renders of this viewport.
 *
 * @param viewport Viewport to access, NULL for the default one.
 */
R3DAPI R3D_Environment* R3D_GetEnvironment(R3D_Viewport* viewport);

/**
 * @brief Replaces the whole environment of a viewport.
 *
 * @param viewport Viewport to configure, NULL for the default one.
 * @param env Environment to copy, ignored if NULL.
 */
R3DAPI void R3D_SetEnvironment(R3D_Viewport* viewport, const R3D_Environment* env);

/** @brief Returns the background and skybox settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvBackground R3D_GetBackground(const R3D_Viewport* viewport);

/** @brief Sets the background and skybox settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetBackground(R3D_Viewport* viewport, R3D_EnvBackground background);

/** @brief Returns the ambient lighting settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvAmbient R3D_GetAmbient(const R3D_Viewport* viewport);

/** @brief Sets the ambient lighting settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetAmbient(R3D_Viewport* viewport, R3D_EnvAmbient ambient);

/** @brief Returns the screen space ambient occlusion settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvSSAO R3D_GetSSAO(const R3D_Viewport* viewport);

/** @brief Sets the screen space ambient occlusion settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetSSAO(R3D_Viewport* viewport, R3D_EnvSSAO ssao);

/** @brief Returns the screen space global illumination settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvSSGI R3D_GetSSGI(const R3D_Viewport* viewport);

/** @brief Sets the screen space global illumination settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetSSGI(R3D_Viewport* viewport, R3D_EnvSSGI ssgi);

/** @brief Returns the screen space reflections settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvSSR R3D_GetSSR(const R3D_Viewport* viewport);

/** @brief Sets the screen space reflections settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetSSR(R3D_Viewport* viewport, R3D_EnvSSR ssr);

/** @brief Returns the fog settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvFog R3D_GetFog(const R3D_Viewport* viewport);

/** @brief Sets the fog settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetFog(R3D_Viewport* viewport, R3D_EnvFog fog);

/** @brief Returns the volumetric fog settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvVolumetricFog R3D_GetVolumetricFog(const R3D_Viewport* viewport);

/** @brief Sets the volumetric fog settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetVolumetricFog(R3D_Viewport* viewport, R3D_EnvVolumetricFog volumetricFog);

/** @brief Returns the depth of field settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvDoF R3D_GetDoF(const R3D_Viewport* viewport);

/** @brief Sets the depth of field settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetDoF(R3D_Viewport* viewport, R3D_EnvDoF dof);

/** @brief Returns the bloom settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvBloom R3D_GetBloom(const R3D_Viewport* viewport);

/** @brief Sets the bloom settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetBloom(R3D_Viewport* viewport, R3D_EnvBloom bloom);

/** @brief Returns the auto exposure settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvAutoExposure R3D_GetAutoExposure(const R3D_Viewport* viewport);

/** @brief Sets the auto exposure settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetAutoExposure(R3D_Viewport* viewport, R3D_EnvAutoExposure autoExposure);

/** @brief Returns the tone mapping settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvTonemap R3D_GetTonemap(const R3D_Viewport* viewport);

/** @brief Sets the tone mapping settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetTonemap(R3D_Viewport* viewport, R3D_EnvTonemap tonemap);

/** @brief Returns the color grading settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvColorGrading R3D_GetColorGrading(const R3D_Viewport* viewport);

/** @brief Sets the color grading settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetColorGrading(R3D_Viewport* viewport, R3D_EnvColorGrading colorGrading);

#ifdef __cplusplus
} // extern "C"
#endif

/** @} */ // end of Environment

#endif // R3D_ENVIRONMENT_H
