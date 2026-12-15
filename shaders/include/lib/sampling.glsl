/* sampling.glsl -- Sampling helper functions.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "../ubo/frame.glsl"
#include "math.glsl"

// ================================
// Structures
// ================================

struct S_UpsampleWeights {
    ivec2 center;
    ivec2 maxCoord;
    float w[9];
};

// ================================
// Upsampling Functions
// ================================

// 3x3 bilateral upsample: bilinear weights, the outer ring takes over when the inner texels are rejected.
// 'depthGradient' is linear depth per screen unit along the plane of the pixel, zero without plane.

#define S_UPSAMPLE_RING_WEIGHT 0.02
#define S_UPSAMPLE_NORMAL_POWER 8.0

struct S_UpsampleSetup {
    vec2 f;
    vec2 texelGradient;
    float planeBias;
    float invTolerance;
};

S_UpsampleSetup S_SetupUpsample(vec2 depthRes, vec2 screenCoord, float refDepth, vec2 depthGradient, float tolerance, out S_UpsampleWeights r)
{
    vec2 pixLow = screenCoord * depthRes - 0.5;
    vec2 center = floor(pixLow + 0.5);

    S_UpsampleSetup su;
    su.f = pixLow - center;

    su.texelGradient = depthGradient / depthRes;

    // The half resolution depth is the closest of its 2x2 block
    su.planeBias = 0.25 * (abs(su.texelGradient.x) + abs(su.texelGradient.y));
    su.invTolerance = 1.0 / (max(refDepth * tolerance, 1e-4) + su.planeBias);

    r.center = ivec2(center);
    r.maxCoord = ivec2(depthRes) - 1;

    return su;
}

ivec2 S_UpsampleTap(S_UpsampleWeights r, int i)
{
    return clamp(r.center + ivec2(i % 3, i / 3) - 1, ivec2(0), r.maxCoord);
}

float S_UpsampleTapWeight(S_UpsampleSetup su, int i, float refDepth, float depth)
{
    vec2 delta = vec2(ivec2(i % 3, i / 3) - 1) - su.f;
    vec2 axis = max(1.0 - abs(delta), 0.0) + S_UPSAMPLE_RING_WEIGHT;

    float expected = refDepth + dot(su.texelGradient, delta) - su.planeBias;
    float x = (depth - expected) * su.invTolerance;
    float denom = 1.0 + x * x;

    return axis.x * axis.y / (denom * denom);
}

void S_NormalizeUpsample(inout S_UpsampleWeights r, float wSum)
{
    float invWSum = 1.0 / max(wSum, 1e-30);
    for (int i = 0; i < 9; i++)
    {
        r.w[i] *= invWSum;
    }
}

S_UpsampleWeights S_ComputeUpsampleWeights(sampler2D depthHalfTex, vec2 screenCoord, float refDepth, vec2 depthGradient, float tolerance)
{
    S_UpsampleWeights r;
    S_UpsampleSetup su = S_SetupUpsample(F_RegionSize(depthHalfTex), screenCoord, refDepth, depthGradient, tolerance, r);

    float wSum = 0.0;
    for (int i = 0; i < 9; i++)
    {
        float depth = texelFetch(depthHalfTex, S_UpsampleTap(r, i), 0).r;
        r.w[i] = S_UpsampleTapWeight(su, i, refDepth, depth);
        wSum += r.w[i];
    }

    S_NormalizeUpsample(r, wSum);
    return r;
}

S_UpsampleWeights S_ComputeUpsampleWeights(sampler2D depthHalfTex, sampler2D normalHalfTex, vec2 screenCoord, float refDepth, vec3 refNormal, vec2 depthGradient, float tolerance)
{
    S_UpsampleWeights r;
    S_UpsampleSetup su = S_SetupUpsample(F_RegionSize(depthHalfTex), screenCoord, refDepth, depthGradient, tolerance, r);

    float wSum = 0.0;
    for (int i = 0; i < 9; i++)
    {
        ivec2 p = S_UpsampleTap(r, i);
        float depth = texelFetch(depthHalfTex, p, 0).r;
        vec3 normal = M_DecodeOctahedral(texelFetch(normalHalfTex, p, 0).rg);
        float facing = pow(0.5 + 0.5 * dot(normal, refNormal), S_UPSAMPLE_NORMAL_POWER) + 1e-4;
        r.w[i] = S_UpsampleTapWeight(su, i, refDepth, depth) * facing;
        wSum += r.w[i];
    }

    S_NormalizeUpsample(r, wSum);
    return r;
}

vec4 S_Upsample(sampler2D source, S_UpsampleWeights uw)
{
    vec4 result = vec4(0.0);
    for (int i = 0; i < 9; i++)
    {
        result += texelFetch(source, S_UpsampleTap(uw, i), 0) * uw.w[i];
    }
    return result;
}

vec4 S_Upsample(sampler2D source, sampler2D depthHalfTex, vec2 screenCoord, float refDepth, vec2 depthGradient, float tolerance)
{
    S_UpsampleWeights uw = S_ComputeUpsampleWeights(depthHalfTex, screenCoord, refDepth, depthGradient, tolerance);
    return S_Upsample(source, uw);
}
