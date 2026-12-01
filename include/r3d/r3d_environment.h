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
 * Controls background, lighting, and visual effects through the R3D_Environment structure.
 * Includes skybox, ambient light, SSAO, bloom, SSR, fog, depth of field, tone mapping,
 * and color grading.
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
        .sampleCount = 16,                              \
        .intensity   = 1.0f,                            \
        .power       = 1.0f,                            \
        .radius      = 1.0f,                            \
        .bias        = 0.03f,                           \
        .enabled     = false,                           \
    }

/** @brief Default SSIL settings, disabled. */
#define R3D_ENV_SSIL_BASE                               \
    R3D_LITERAL(R3D_EnvSSIL) {                          \
        .sampleCount = 16,                              \
        .giIntensity = 1.0f,                            \
        .aoIntensity = 1.0f,                            \
        .aoPower     = 1.0f,                            \
        .radius      = 4.0f,                            \
        .bias        = 0.03f,                           \
        .enabled     = false,                           \
    }

/** @brief Default SSGI settings, disabled. */
#define R3D_ENV_SSGI_BASE                               \
    R3D_LITERAL(R3D_EnvSSGI) {                          \
        .sliceCount      = 4,                           \
        .edgeFade        = 0.1f,                        \
        .distanceFalloff = 1.0f,                        \
        .normalRejection = 0.0f,                        \
        .intensity       = 1.0f,                        \
        .denoiseSteps    = 4,                           \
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
        .levels        = 0.5f,                          \
        .intensity     = 0.05f,                         \
        .threshold     = 0.0f,                          \
        .softThreshold = 0.5f,                          \
        .filterRadius  = 1.0f,                          \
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
        .ssil          = R3D_ENV_SSIL_BASE,             \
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
 * @brief Bloom effect modes.
 *
 * Different blending methods for the bloom glow effect.
 */
typedef enum R3D_Bloom {
    R3D_BLOOM_DISABLED,     ///< No bloom effect applied
    R3D_BLOOM_MIX,          ///< Linear interpolation blend between scene and bloom
    R3D_BLOOM_ADDITIVE,     ///< Additive blending, intensifying bright regions
    R3D_BLOOM_SCREEN        ///< Screen blending for softer highlight enhancement
} R3D_Bloom;

/**
 * @brief Fog effect modes.
 *
 * Distance-based fog density distribution methods.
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
 * @brief Tone mapping algorithms.
 *
 * HDR to LDR color compression methods.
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
 * @brief Background and skybox configuration.
 *
 * @note A transparent or semi-transparent background color is supported,
 * but effects that blur/spread geometry (like bloom or DoF) will bleed
 * or fade at silhouettes instead of blending with real content behind.
 */
typedef struct R3D_EnvBackground {
    Color color;            ///< Background color when there is no skybox
    float energy;           ///< Energy multiplier applied to background (skybox or color)
    float skyBlur;          ///< Sky blur factor [0,1], based on mipmaps, very fast
    R3D_Cubemap sky;        ///< Skybox asset (used if ID is non-zero)
    Quaternion rotation;    ///< Skybox rotation (pitch, yaw, roll as quaternion)
} R3D_EnvBackground;

/**
 * @brief Ambient lighting configuration.
 */
typedef struct R3D_EnvAmbient {
    Color color;            ///< Ambient light color when there is no ambient map
    float energy;           ///< Energy multiplier for ambient light (map or color)
    R3D_AmbientMap map;     ///< IBL environment map, can be generated from skybox
} R3D_EnvAmbient;

/**
 * @brief Screen Space Ambient Occlusion (SSAO) settings.
 *
 * Darkens areas where surfaces are close together, such as corners and crevices.
 */
typedef struct R3D_EnvSSAO {
    int sampleCount;        ///< Number of samples to compute SSAO (default: 16)
    float intensity;        ///< Base occlusion strength multiplier (default: 1.0)
    float power;            ///< Exponential falloff for sharper darkening (default: 1.0)
    float radius;           ///< Sampling radius in world space (default: 1.0)
    float bias;             ///< Depth bias to prevent self-occlusion artifacts, in world-space units (default: 0.03)
    bool enabled;           ///< Enable/disable SSAO effect (default: false)
} R3D_EnvSSAO;

/**
 * @brief Screen Space Indirect Lighting (SSIL) settings.
 *
 * Extends the SSAO algorithm with a global illumination component: occluding
 * surfaces not only darken the fragment (ambient occlusion) but also transfer
 * their color to it (indirect light bounce). A larger radius than SSAO is
 * generally preferable to capture meaningful indirect lighting contributions.
 */
typedef struct R3D_EnvSSIL {
    int sampleCount;        ///< Number of samples to compute SSIL (default: 16)
    float giIntensity;      ///< Indirect light strength multiplier (default: 1.0)
    float aoIntensity;      ///< Ambient occlusion strength multiplier (default: 1.0)
    float aoPower;          ///< Exponential falloff for sharper occlusion darkening (default: 1.0)
    float radius;           ///< Sampling radius in world space (default: 4.0)
    float bias;             ///< Depth bias to prevent self-occlusion artifacts, in world-space units (default: 0.03)
    bool enabled;           ///< Enable/disable SSIL effect (default: false)
} R3D_EnvSSIL;

/**
 * @brief Screen Space Global Illumination (SSGI) settings.
 *
 * Computes indirect lighting from the scene's visible surfaces in real time.
 */
typedef struct R3D_EnvSSGI {
    int sliceCount;         ///< Number of directions sampled per pixel. Higher = fewer noise streaks, higher cost. (default: 4)
    float edgeFade;         ///< Fades out GI near screen edges to hide emissive objects partially off-screen. (default: 0.1)
    float distanceFalloff;  ///< How quickly indirect light fades with distance. Higher = shorter reach, darker result. (default: 1.0)
    float normalRejection;  ///< Prevents surfaces from receiving light through their own backside. 0 = off, 1 = physically correct. May look inconsistent with non-directional emissives. (default: 0.0)
    float intensity;        ///< Brightness of the indirect lighting. Dimly lit scenes may require significantly higher values to show probable contribution. (default: 1.0)
    int denoiseSteps;       ///< Number of denoiser passes. Higher = smoother result, slightly higher cost. (default: 4)
    bool enabled;           ///< Enable or disable SSGI entirely. (default: false)
} R3D_EnvSSGI;

/**
 * @brief Screen Space Reflections (SSR) settings.
 *
 * Real-time reflections calculated in screen space.
 */
typedef struct R3D_EnvSSR {
    int maxIterations;      ///< Maximum ray marching iterations (default: 64)
    float thickness;        ///< Depth tolerance for valid hits (default: 0.5)
    float edgeFade;         ///< Screen edge fade start [0,1] (default: 0.25)
    bool enabled;           ///< Enable/disable SSR (default: false)
} R3D_EnvSSR;

/**
 * @brief Atmospheric fog effect settings.
 */
typedef struct R3D_EnvFog {
    R3D_Fog mode;           ///< Fog distribution mode (default: R3D_FOG_DISABLED)
    Color color;            ///< Fog tint color (default: white)
    float start;            ///< Linear mode: distance where fog begins (default: 1.0)
    float end;              ///< Linear mode: distance of full fog density (default: 50.0)
    float density;          ///< Exponential modes: fog thickness factor (default: 0.05)
    float skyAffect;        ///< Fog influence on skybox [0-1] (default: 0.5)
} R3D_EnvFog;

/**
 * @brief Volumetric fog effect settings.
 */
typedef struct R3D_EnvVolumetricFog {
    float scatteringDensity;    ///< Light scattering thickness; higher = more visible light rays (default: 0.01)
    float absorptionDensity;    ///< Light absorption thickness; higher = darker scene (default: 0.03)
    Color scatteringColor;      ///< Tint color of scattered light rays (default: WHITE)
    float anisotropy;           ///< Scattering direction: 0 = uniform, >0 = forward (haze), <0 = backward (default: 0.5)
    Color emissionColor;        ///< Color emitted by the fog regardless of lighting (default: WHITE)
    float emissionEnergy;       ///< Emission brightness; 0 disables emission (default: 0.0)
    float skyAffect;            ///< Fog influence on the skybox [0-1] (default: 0.5)
    float length;               ///< Maximum fog render distance in world units (default: 50.0)
    float stepSize;             ///< Ray-march step size; smaller = higher quality, lower performance (default: 1.0)
    bool enabled;               ///< Enables or disables the volumetric fog (default: false)
} R3D_EnvVolumetricFog;

/**
 * @brief Depth of Field (DoF) camera focus settings.
 *
 * Blurs objects outside the focal plane.
 */
typedef struct R3D_EnvDoF {
    R3D_DoF mode;           ///< Enable/disable state (default: R3D_DOF_DISABLED)
    float focusPoint;       ///< Focus distance in meters from camera (default: 10.0)
    float focusScale;       ///< Depth of field depth: lower = shallower (default: 1.0)
    float nearScale;        ///< Near blur intensity: 0.0 = disabled, 1.0 = symmetric to far (default: 1.0)
    float maxBlurSize;      ///< Maximum blur radius, similar to aperture (default: 20.0)
} R3D_EnvDoF;

/**
 * @brief Bloom post-processing settings.
 *
 * Glow effect around bright areas in the scene.
 */
typedef struct R3D_EnvBloom {
    R3D_Bloom mode;         ///< Bloom blending mode (default: R3D_BLOOM_DISABLED)
    float levels;           ///< Mipmap spread factor [0-1]: higher = wider glow (default: 0.5)
    float intensity;        ///< Bloom strength multiplier (default: 0.05)
    float threshold;        ///< Minimum brightness to trigger bloom (default: 0.0)
    float softThreshold;    ///< Softness of brightness cutoff transition (default: 0.5)
    float filterRadius;     ///< Blur filter radius during upscaling (default: 1.0)
} R3D_EnvBloom;

/**
 * @brief Auto exposure post-processing settings.
 *
 * Automatically adjusts scene exposure from average luminance,
 * simulating eye adaptation. Adaptation should physically be
 * faster toward bright scenes than toward dark scenes,
 * as dark adaptation is slower.
 *
 * @note The adaptation history is kept per viewport, render a viewport using auto exposure at most once per frame.
 */
typedef struct R3D_EnvAutoExposure {
    float minEV;                ///< Minimum measured luminance in EV stops, relative to middle gray (default: -1.0)
    float maxEV;                ///< Maximum measured luminance in EV stops, relative to middle gray (default:  1.0)
    float exposureCompensation; ///< Artistic exposure bias in EV stops: +1 = one stop brighter (default: 0.0)
    float adaptationToBright;   ///< Time constant in seconds when scene luminance increases; lower = faster (default: 0.5)
    float adaptationToDark;     ///< Time constant in seconds when scene luminance decreases; lower = faster (default: 1.0)
    bool enabled;               ///< Enable auto exposure (default: false)
} R3D_EnvAutoExposure;

/**
 * @brief Tone mapping and exposure settings.
 *
 * Converts HDR colors to displayable LDR range.
 */
typedef struct R3D_EnvTonemap {
    R3D_Tonemap mode;       ///< Tone mapping algorithm (default: R3D_TONEMAP_LINEAR)
    float exposure;         ///< Scene brightness multiplier (default: 1.0)
    float white;            ///< Reference white point (not used for AGX) (default: 1.0)
} R3D_EnvTonemap;

/**
 * @brief Color grading adjustments.
 *
 * Final color correction applied after all other effects.
 */
typedef struct R3D_EnvColorGrading {
    float brightness;       ///< Overall brightness multiplier (default: 1.0)
    float contrast;         ///< Contrast between dark and bright areas (default: 1.0)
    float saturation;       ///< Color intensity (default: 1.0)
} R3D_EnvColorGrading;

/**
 * @brief Complete environment configuration structure.
 *
 * Contains all rendering environment parameters: background, lighting, and post-processing effects.
 * Initialize with R3D_ENVIRONMENT_BASE for default values.
 */
typedef struct R3D_Environment {
    R3D_EnvBackground    background;     ///< Background and skybox settings
    R3D_EnvAmbient       ambient;        ///< Ambient lighting configuration
    R3D_EnvSSAO          ssao;           ///< Screen space ambient occlusion
    R3D_EnvSSIL          ssil;           ///< Screen space indirect lighting
    R3D_EnvSSGI          ssgi;           ///< Screen space global illumination
    R3D_EnvSSR           ssr;            ///< Screen space reflections
    R3D_EnvFog           fog;            ///< Atmospheric fog
    R3D_EnvVolumetricFog volumetricFog;  ///< Volumetric fog
    R3D_EnvDoF           dof;            ///< Depth of field focus effect
    R3D_EnvBloom         bloom;          ///< Bloom glow effect
    R3D_EnvAutoExposure  autoExposure;   ///< Auto exposure effect
    R3D_EnvTonemap       tonemap;        ///< HDR tone mapping
    R3D_EnvColorGrading  colorGrading;   ///< Color grading adjustments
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

/** @brief Returns the screen space indirect lighting settings of a viewport (NULL for the default one). */
R3DAPI R3D_EnvSSIL R3D_GetSSIL(const R3D_Viewport* viewport);

/** @brief Sets the screen space indirect lighting settings of a viewport (NULL for the default one). */
R3DAPI void R3D_SetSSIL(R3D_Viewport* viewport, R3D_EnvSSIL ssil);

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
