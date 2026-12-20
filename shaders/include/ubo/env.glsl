/* env.glsl -- Environment data structures and uniform block, the settings of R3D_Environment.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// ================================
// Constants: Fog Modes
// ================================

#define FOG_DISABLED        0
#define FOG_LINEAR          1
#define FOG_EXP2            2
#define FOG_EXP             3

// ================================
// Constants: Bloom Modes
// ================================

#define BLOOM_MIX           1
#define BLOOM_ADDITIVE      2
#define BLOOM_SCREEN        3

// ================================
// Constants: Tonemap Modes
// ================================

#define TONEMAP_LINEAR      0
#define TONEMAP_REINHARD    1
#define TONEMAP_FILMIC      2
#define TONEMAP_ACES        3
#define TONEMAP_AGX         4

// ================================
// Structures
// ================================

struct E_Ambient {
    vec4 rotation;
    vec4 color;
    float energy;
    int irradiance;         //< Row of the spherical harmonics, -1 if none
    int prefilter;          //< Layer of the cubemap, -1 if none
};

struct E_Ssao {
    int sliceCount;
    int stepCount;
    float radius;
    float thinCompensation;
    float intensity;
    float power;
    bool enabled;
};

struct E_Ssgi {
    int sliceCount;
    float edgeFade;
    float distanceFalloff;
    float normalRejection;
    float intensity;
    float aoIntensity;
    float aoPower;
    bool enabled;
};

struct E_Ssr {
    int maxLevel;
    int maxIterations;
    float thickness;
    float edgeFade;
    bool enabled;
};

struct E_Fog {
    vec4 color;
    float start;
    float end;
    float density;
    float skyAffect;
    int mode;
};

struct E_VFog {
    vec4 scatteringColor;
    vec4 emissionColor;
    float scatteringDensity;
    float absorptionDensity;
    float anisotropy;
    float emissionEnergy;
    float skyAffect;
    float dist;
    float stepSize;
    bool enabled;
};

struct E_Dof {
    float focusPoint;
    float focusScale;
    float nearScale;
    float maxBlurSize;
    int mode;
};

struct E_Bloom {
    vec4 prefilter;
    float intensity;
    int mode;
};

struct E_Tonemap {
    float exposure;
    float white;
    int mode;
};

struct E_Bcs {
    float brightness;
    float contrast;
    float saturation;
};

// ================================
// Uniform Block
// ================================

layout(std140) uniform EnvBlock {
    E_Ambient uAmbient;
    E_Ssao uSsao;
    E_Ssgi uSsgi;
    E_Ssr uSsr;
    E_Fog uFog;
    E_VFog uVFog;
    E_Dof uDof;
    E_Bloom uBloom;
    E_Tonemap uTonemap;
    E_Bcs uBcs;
};
