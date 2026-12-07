/* cubemap_prefilter.frag -- Prefiltered cubemap generation fragment shader
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#version 330 core

// ================================
// Constants
// ================================

#define EPSILON 1e-6

// ================================
// Includes
// ================================

#include <lib/math.glsl>

// ================================
// In - Varyings
// ================================

in vec3 vPosition;

// ================================
// Out - Fragments
// ================================

out vec4 FragColor;

// ================================
// Samplers & Uniforms
// ================================

uniform samplerCube uSourceTex;     //< Source cubemap
uniform float uSourceNumLevels;     //< Level count of the source cubemap
uniform float uSourceFaceSize;      //< Resolution of the source cubemap
uniform float uRoughness;           //< Roughness (relative to mip level)
uniform int uSampleCount;           //< Number of samples per texel

// ================================
// Helper Functions
// ================================

float DistributionGGX(vec3 N, vec3 H, float a2)
{
    float NoH = max(dot(N, H), 0.0);
    float NoH2 = NoH * NoH;

    float nom = a2;
    float denom = (NoH2 * (a2 - 1.0) + 1.0);
    denom = M_PI * denom * denom;

    return nom / max(denom, EPSILON);
}

vec3 ImportanceSampleGGX(vec2 Xi, float a, mat3 OBN)
{
    float phi = M_TAU * Xi.x;
    float cosTheta = sqrt((1.0 - Xi.y) / (1.0 + (a * a - 1.0) * Xi.y));
    float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));

    // Spherical coordinates -> Cartesian (halfway vector)
    vec3 H;
    H.x = cos(phi) * sinTheta;
    H.y = sin(phi) * sinTheta;
    H.z = cosTheta;

    // Transformation to world space
    return normalize(OBN * H);
}

float ComputeMipLevel(float pdf, float cubeResolution)
{
    float saTexel = 4.0 * M_PI / (6.0 * cubeResolution * cubeResolution);
    float saSample = 1.0 / (float(uSampleCount) * max(pdf, EPSILON));
    return max(0.0, 0.5 * log2(saSample / saTexel));
}

// ================================
// Main Function
// ================================

void main()
{
    /* Get the world space direction for this texel */

    vec3 N = normalize(vPosition);
    vec3 V = N;

    /* Handle the case where roughness = 0 (perfect mirror) */

    if (uRoughness <= EPSILON)
    {
        FragColor = textureLod(uSourceTex, N, 0.0);
        return;
    }

    /* Pre calculate invariants */

    float a = uRoughness * uRoughness;
    float a2 = a * a;

    mat3 OBN = M_OrthonormalBasis(N);

    /* Convolve environment map */

    vec3 prefilteredColor = vec3(0.0);
    float totalWeight = 0.0;

    for (uint i = 0u; i < uint(uSampleCount); ++i)
    {
        vec2 Xi = M_Hammersley(i, uint(uSampleCount));
        vec3 H = ImportanceSampleGGX(Xi, a, OBN);
        vec3 L = normalize(reflect(-V, H));

        float NoL = max(dot(N, L), 0.0);

        if (NoL > EPSILON)
        {
            float D = DistributionGGX(N, H, a2);
            float NoH = max(dot(N, H), 0.0);
            float HdotV = max(dot(H, V), 0.0);

            float pdf = (D * NoH) / max(4.0 * HdotV, EPSILON);
            float mipLevel = ComputeMipLevel(pdf, uSourceFaceSize);
            mipLevel = clamp(mipLevel, 0.0, uSourceNumLevels - 1.0);

            vec3 sampleColor = textureLod(uSourceTex, L, mipLevel).rgb;
            prefilteredColor += sampleColor * NoL;
            totalWeight += NoL;
        }
    }

    /* Normalize and store */

    prefilteredColor = prefilteredColor / max(totalWeight, EPSILON);
    FragColor = vec4(prefilteredColor, 1.0);
}
