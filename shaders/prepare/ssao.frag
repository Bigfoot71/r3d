/* ssao.frag -- Ground Truth Ambient Occlusion
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// Adapted from XeGTAO (Intel, MIT), after Jimenez et al. "Practical Real-Time Strategies for Accurate Indirect Occlusion"
// Modified: half resolution, fragment passes, orthographic support
// Modified: without TEMPORAL, 4x4 pattern noise and a denoiser covering the whole pattern
// Modified: with TEMPORAL, the noise is accumulated at half resolution before the denoiser
// SEE: https://github.com/GameTechDev/XeGTAO
// SEE: https://www.activision.com/cdn/research/Practical_Real_Time_Strategies_for_Accurate_Indirect_Occlusion_NEW%20VERSION_COLOR.pdf

#version 330 core

// ================================
// Constants
// ================================

const float RADIUS_MULTIPLIER = 1.457;
const float FALLOFF_RANGE = 0.615;
const float SAMPLE_DISTRIBUTION_POWER = 2.0;
const float DEPTH_MIP_SAMPLING_OFFSET = 3.3;
const float DEPTH_MIP_LEVELS = 5.0;
const float OCCLUSION_TERM_SCALE = 1.5;         //< Headroom for the UNORM storage before denoising

// ================================
// Includes
// ================================

#include <wrap/view.glsl>
#include <lib/math.glsl>
#include <ubo/env.glsl>

// ================================
// Common
// ================================

/* Edge stopping weights LRTB from linear depths */
vec4 CalculateEdges(float centerZ, float leftZ, float rightZ, float topZ, float bottomZ)
{
    vec4 edgesLRTB = vec4(leftZ, rightZ, topZ, bottomZ) - centerZ;

    float slopeLR = (edgesLRTB.y - edgesLRTB.x) * 0.5;
    float slopeTB = (edgesLRTB.w - edgesLRTB.z) * 0.5;
    vec4 edgesLRTBSlopeAdjusted = edgesLRTB + vec4(slopeLR, -slopeLR, slopeTB, -slopeTB);
    edgesLRTB = min(abs(edgesLRTB), abs(edgesLRTBSlopeAdjusted));

    return clamp(1.25 - edgesLRTB / (centerZ * 0.011), 0.0, 1.0);
}

float PackEdges(vec4 edgesLRTB)
{
    edgesLRTB = round(clamp(edgesLRTB, 0.0, 1.0) * 2.9);
    return dot(edgesLRTB, vec4(64.0 / 255.0, 16.0 / 255.0, 4.0 / 255.0, 1.0 / 255.0));
}

vec4 UnpackEdges(float packedEdges)
{
    uint p = uint(packedEdges * 255.5);
    return clamp(vec4(uvec4(p >> 6u, p >> 4u, p >> 2u, p) & 3u) / 3.0, 0.0, 1.0);
}

float FalloffMul(float effectRadius)
{
    return -1.0 / (FALLOFF_RANGE * effectRadius);
}

float FalloffAdd(float effectRadius)
{
    float falloffFrom = effectRadius * (1.0 - FALLOFF_RANGE);
    return falloffFrom / (FALLOFF_RANGE * effectRadius) + 1.0;
}

// ================================
// Depth Mip Pass
// ================================

#if defined(DEPTH_MIP)

out float FragDepth;

uniform sampler2D uDepthTex;    //< Previous level

/* Average weighted toward the farthest depth */
void main()
{
    ivec2 base = 2 * ivec2(gl_FragCoord.xy);
    ivec2 maxCoord = ivec2(F_RegionSize(uDepthTex)) - 1;

    vec4 depths = vec4(
        texelFetch(uDepthTex, min(base + ivec2(0, 0), maxCoord), 0).r,
        texelFetch(uDepthTex, min(base + ivec2(1, 0), maxCoord), 0).r,
        texelFetch(uDepthTex, min(base + ivec2(0, 1), maxCoord), 0).r,
        texelFetch(uDepthTex, min(base + ivec2(1, 1), maxCoord), 0).r
    );

    float maxDepth = max(max(depths.x, depths.y), max(depths.z, depths.w));

    const float depthRangeScaleFactor = 0.75;
    float effectRadius = depthRangeScaleFactor * uSsao.radius * RADIUS_MULTIPLIER;

    vec4 weights = clamp((maxDepth - depths) * FalloffMul(effectRadius) + FalloffAdd(effectRadius), 0.0, 1.0);

    FragDepth = dot(weights, depths) / dot(weights, vec4(1.0));
}

#endif // DEPTH_MIP

// ================================
// Occlusion Pass
// ================================

#if defined(OCCLUSION)

out vec2 FragOcclusion;         //< Scaled visibility, packed edges

uniform sampler2D uDepthTex;    //< Filtered mip chain
uniform sampler2D uNormalTex;

uniform float uMaxLevel;

float FastSqrt(float x)
{
    return intBitsToFloat(0x1fbd1df5 + (floatBitsToInt(x) >> 1));
}

float FastACos(float x)
{
    float ax = abs(x);
    float res = (-0.156583 * ax + M_HPI) * FastSqrt(1.0 - ax);
    return (x >= 0.0) ? res : M_PI - res;
}

#if defined(TEMPORAL)

uint HilbertIndex(uvec2 p)
{
    uint index = 0u;
    for (uint level = 32u; level > 0u; level /= 2u)
    {
        uint regionX = ((p.x & level) > 0u) ? 1u : 0u;
        uint regionY = ((p.y & level) > 0u) ? 1u : 0u;
        index += level * level * ((3u * regionX) ^ regionY);
        if (regionY == 0u)
        {
            if (regionX == 1u) p = uvec2(63u) - p;
            p = p.yx;
        }
    }
    return index;
}

/* R2 sequence along a Hilbert curve, shifted each frame */
vec2 SpatialNoise(ivec2 pixCoord)
{
    uint index = HilbertIndex(uvec2(pixCoord) % 64u);
    index += 288u * uint(uFrame.jitterIndex);
    return fract(0.5 + float(index) * vec2(0.75487766624669276005, 0.5698402909980532659114));
}

#else // TEMPORAL

/* 4x4 pattern of slice and step offsets */
vec2 SpatialNoise(ivec2 pixCoord)
{
    const int GF4_MUL2[4] = int[4](0, 2, 3, 1);
    ivec2 pattern = pixCoord & 3;
    // Orthogonal Latin squares, each row and column covers every quarter of both offsets
    int index = 4 * (pattern.x ^ pattern.y) + (pattern.x ^ GF4_MUL2[pattern.y]);
    return M_Hammersley(uint(index), 16u);
}

#endif // TEMPORAL

vec2 gRegionSize;
vec2 gInvTexSize;

float SampleDepth(vec2 pixPos, float level)
{
    vec2 clamped = clamp(pixPos, vec2(0.5), gRegionSize - 0.5);
    return textureLod(uDepthTex, clamped * gInvTexSize, level).r;
}

void main()
{
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);

    gRegionSize = F_RegionSize(uDepthTex);
    gInvTexSize = 1.0 / vec2(textureSize(uDepthTex, 0));
    ivec2 maxCoord = ivec2(gRegionSize) - 1;

    float viewspaceZ = texelFetch(uDepthTex, pixCoord, 0).r;
    float pixLZ = texelFetch(uDepthTex, max(pixCoord + ivec2(-1, 0), ivec2(0)), 0).r;
    float pixRZ = texelFetch(uDepthTex, min(pixCoord + ivec2(1, 0), maxCoord), 0).r;
    float pixTZ = texelFetch(uDepthTex, min(pixCoord + ivec2(0, 1), maxCoord), 0).r;
    float pixBZ = texelFetch(uDepthTex, max(pixCoord + ivec2(0, -1), ivec2(0)), 0).r;

    float packedEdges = PackEdges(CalculateEdges(viewspaceZ, pixLZ, pixRZ, pixTZ, pixBZ));

    viewspaceZ *= 0.99920;      // FP16 depth

    vec2 pixCenter = gl_FragCoord.xy;
    vec3 pixCenterPos = V_GetViewPosition(pixCenter / gRegionSize, viewspaceZ);
    vec3 viewVec = (uView.projMode == V_PROJ_ORTHO) ? vec3(0.0, 0.0, 1.0) : normalize(-pixCenterPos);
    vec3 viewspaceNormal = V_GetViewNormal(uNormalTex, pixCoord);

    float effectRadius = uSsao.radius * RADIUS_MULTIPLIER;
    float falloffMul = FalloffMul(effectRadius);
    float falloffAdd = FalloffAdd(effectRadius);
    float thinOccluderCompensation = uSsao.thinCompensation;

    float sliceCount = float(max(uSsao.sliceCount, 1));
    float stepsPerSlice = float(max(uSsao.stepCount, 1));
    vec2 localNoise = SpatialNoise(pixCoord);

    float pixelSize = 2.0 / (uView.proj[1][1] * gRegionSize.y);
    if (uView.projMode != V_PROJ_ORTHO) pixelSize *= viewspaceZ;

    const float pixelTooCloseThreshold = 1.3;
    float screenspaceRadius = effectRadius / pixelSize;

    float visibility = clamp((10.0 - screenspaceRadius) / 100.0, 0.0, 1.0) * 0.5;
    float minS = pixelTooCloseThreshold / screenspaceRadius;

    for (float slice = 0.0; slice < sliceCount; slice++)
    {
        float sliceK = (slice + localNoise.x) / sliceCount;
        float phi = sliceK * M_PI;
        float cosPhi = cos(phi);
        float sinPhi = sin(phi);
        vec2 omega = vec2(cosPhi, sinPhi) * screenspaceRadius;

        vec3 directionVec = vec3(cosPhi, sinPhi, 0.0);
        vec3 orthoDirectionVec = directionVec - dot(directionVec, viewVec) * viewVec;
        vec3 axisVec = normalize(cross(orthoDirectionVec, viewVec));
        vec3 projectedNormalVec = viewspaceNormal - axisVec * dot(viewspaceNormal, axisVec);

        float signNorm = sign(dot(orthoDirectionVec, projectedNormalVec));
        float projectedNormalVecLength = length(projectedNormalVec);
        float cosNorm = clamp(dot(projectedNormalVec, viewVec) / projectedNormalVecLength, 0.0, 1.0);

        float n = signNorm * FastACos(cosNorm);

        float lowHorizonCos0 = cos(n + M_HPI);
        float lowHorizonCos1 = cos(n - M_HPI);
        float horizonCos0 = lowHorizonCos0;
        float horizonCos1 = lowHorizonCos1;

        for (float step = 0.0; step < stepsPerSlice; step++)
        {
            float stepBaseNoise = (slice + step * stepsPerSlice) * 0.6180339887498948482;
            float stepNoise = fract(localNoise.y + stepBaseNoise);
            float s = (step + stepNoise) / stepsPerSlice;
            s = pow(s, SAMPLE_DISTRIBUTION_POWER);
            s += minS;

            vec2 sampleOffset = s * omega;
            float sampleOffsetLength = length(sampleOffset);
            float mipLevel = clamp(log2(sampleOffsetLength) - DEPTH_MIP_SAMPLING_OFFSET, 0.0, min(DEPTH_MIP_LEVELS, uMaxLevel));
            sampleOffset = round(sampleOffset);

            vec2 samplePix0 = pixCenter + sampleOffset;
            float SZ0 = SampleDepth(samplePix0, mipLevel);
            vec3 samplePos0 = V_GetViewPosition(samplePix0 / gRegionSize, SZ0);

            vec2 samplePix1 = pixCenter - sampleOffset;
            float SZ1 = SampleDepth(samplePix1, mipLevel);
            vec3 samplePos1 = V_GetViewPosition(samplePix1 / gRegionSize, SZ1);

            vec3 sampleDelta0 = samplePos0 - pixCenterPos;
            vec3 sampleDelta1 = samplePos1 - pixCenterPos;
            float sampleDist0 = length(sampleDelta0);
            float sampleDist1 = length(sampleDelta1);

            vec3 sampleHorizonVec0 = sampleDelta0 / sampleDist0;
            vec3 sampleHorizonVec1 = sampleDelta1 / sampleDist1;

            float falloffBase0 = length(vec3(sampleDelta0.xy, sampleDelta0.z * (1.0 + thinOccluderCompensation)));
            float falloffBase1 = length(vec3(sampleDelta1.xy, sampleDelta1.z * (1.0 + thinOccluderCompensation)));
            float weight0 = clamp(falloffBase0 * falloffMul + falloffAdd, 0.0, 1.0);
            float weight1 = clamp(falloffBase1 * falloffMul + falloffAdd, 0.0, 1.0);

            float shc0 = dot(sampleHorizonVec0, viewVec);
            float shc1 = dot(sampleHorizonVec1, viewVec);
            shc0 = mix(lowHorizonCos0, shc0, weight0);
            shc1 = mix(lowHorizonCos1, shc1, weight1);

            horizonCos0 = max(horizonCos0, shc0);
            horizonCos1 = max(horizonCos1, shc1);
        }

        projectedNormalVecLength = mix(projectedNormalVecLength, 1.0, 0.05);

        float h0 = -FastACos(horizonCos1);
        float h1 = FastACos(horizonCos0);

        float iarc0 = (cosNorm + 2.0 * h0 * sin(n) - cos(2.0 * h0 - n)) / 4.0;
        float iarc1 = (cosNorm + 2.0 * h1 * sin(n) - cos(2.0 * h1 - n)) / 4.0;
        visibility += projectedNormalVecLength * (iarc0 + iarc1);
    }

    visibility /= sliceCount;
    visibility = pow(visibility, uSsao.power);
    visibility = max(0.03, visibility);

    FragOcclusion = vec2(clamp(visibility / OCCLUSION_TERM_SCALE, 0.0, 1.0), packedEdges);
}

#endif // OCCLUSION

// ================================
// Accumulate Pass
// ================================

#if defined(ACCUMULATE)

#include <ubo/temporal.glsl>

const float HISTORY_WEIGHT = 0.9;
const float DEPTH_TOLERANCE = 0.05;     //< Relative depth change rejecting the history

layout(location = 0) out vec2 FragOcclusion;    //< Scaled visibility, packed edges
layout(location = 1) out vec2 FragHistory;      //< Scaled visibility, linear depth

uniform sampler2D uSourceTex;       //< Occlusion of this frame
uniform sampler2D uDepthTex;        //< Linear depth, level 0
uniform sampler2D uHistoryTex;      //< Previous history
uniform sampler2D uVelocityTex;     //< Full resolution
uniform usampler2D uSelectorTex;    //< Full resolution texel kept by the depth downsample

uniform bool uHistoryValid;

/* The pixel-frequency noise is accumulated here, at half resolution, before being denoised */
void main()
{
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);
    ivec2 maxCoord = ivec2(F_RegionSize(uSourceTex)) - 1;

    vec2 current = texelFetch(uSourceTex, pixCoord, 0).rg;
    float z = texelFetch(uDepthTex, pixCoord, 0).r;

    float ao = current.x;

    if (uHistoryValid)
    {
        float aoMin = ao, aoMax = ao;
        for (int y = -1; y <= 1; y++) {
            for (int x = -1; x <= 1; x++) {
                float v = texelFetch(uSourceTex, clamp(pixCoord + ivec2(x, y), ivec2(0), maxCoord), 0).r;
                aoMin = min(aoMin, v);
                aoMax = max(aoMax, v);
            }
        }

        // Velocity of the full resolution texel kept by the depth downsample
        uint index = texelFetch(uSelectorTex, pixCoord, 0).r;
        ivec2 fullCoord = 2 * pixCoord + ivec2(index & 1u, index >> 1u);
        vec2 velocity = texelFetch(uVelocityTex, fullCoord, 0).xy;

        // Camera motion when the geometry pass didn't write the velocity
        if (velocity.x >= 1e4) {
            vec4 P = vec4(V_GetWorldPosition((vec2(fullCoord) + 0.5) * uFrame.texelSize, z), 1.0);
            velocity = T_Velocity(uTemporal.viewProj * P, uTemporal.prevViewProj * P);
        }

        // From the center of the half resolution pixel, a still history is read without filtering
        vec2 prevUV = (vec2(pixCoord) + 0.5) / vec2(maxCoord + 1) - velocity;
        if (all(greaterThanEqual(prevUV, vec2(0.0))) && all(lessThanEqual(prevUV, vec2(1.0)))) {
            vec2 history = textureLod(uHistoryTex, F_TexCoordClamped(uHistoryTex, prevUV), 0.0).rg;
            float weight = HISTORY_WEIGHT * clamp(1.0 - abs(history.y - z) / (DEPTH_TOLERANCE * z), 0.0, 1.0);
            ao = mix(ao, clamp(history.x, aoMin, aoMax), weight);
        }
    }

    FragOcclusion = vec2(ao, current.y);
    FragHistory = vec2(ao, z);
}

#endif // ACCUMULATE

// ================================
// Denoise Pass
// ================================

#if defined(DENOISE)

out vec2 FragOcclusion;         //< Scaled visibility, packed edges

uniform sampler2D uSourceTex;

uniform float uBlurBeta;
uniform int uFinalApply;

ivec2 gMaxCoord;

vec2 Fetch(ivec2 coord)
{
    return texelFetch(uSourceTex, clamp(coord, ivec2(0), gMaxCoord), 0).rg;
}

#if defined(TEMPORAL)

void main()
{
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);
    gMaxCoord = ivec2(F_RegionSize(uSourceTex)) - 1;

    float blurAmount = (uFinalApply != 0) ? uBlurBeta : uBlurBeta / 5.0;
    const float diagWeight = 0.85 * 0.5;

    vec2 c  = Fetch(pixCoord);
    vec2 l  = Fetch(pixCoord + ivec2(-1,  0));
    vec2 r  = Fetch(pixCoord + ivec2( 1,  0));
    vec2 t  = Fetch(pixCoord + ivec2( 0,  1));
    vec2 b  = Fetch(pixCoord + ivec2( 0, -1));
    vec2 tl = Fetch(pixCoord + ivec2(-1,  1));
    vec2 tr = Fetch(pixCoord + ivec2( 1,  1));
    vec2 bl = Fetch(pixCoord + ivec2(-1, -1));
    vec2 br = Fetch(pixCoord + ivec2( 1, -1));

    vec4 edgesL = UnpackEdges(l.y);
    vec4 edgesR = UnpackEdges(r.y);
    vec4 edgesT = UnpackEdges(t.y);
    vec4 edgesB = UnpackEdges(b.y);
    vec4 edgesC = UnpackEdges(c.y);

    edgesC *= vec4(edgesL.y, edgesR.x, edgesT.w, edgesB.z);

    const float leakThreshold = 2.5;
    const float leakStrength = 0.5;
    float edginess = (clamp(4.0 - leakThreshold - dot(edgesC, vec4(1.0)), 0.0, 1.0) / (4.0 - leakThreshold)) * leakStrength;
    edgesC = clamp(edgesC + edginess, 0.0, 1.0);

    float weightTL = diagWeight * (edgesC.x * edgesL.z + edgesC.z * edgesT.x);
    float weightTR = diagWeight * (edgesC.z * edgesT.y + edgesC.y * edgesR.z);
    float weightBL = diagWeight * (edgesC.w * edgesB.x + edgesC.x * edgesL.w);
    float weightBR = diagWeight * (edgesC.y * edgesR.w + edgesC.w * edgesB.y);

    float sumWeight = blurAmount;
    float sum = c.x * sumWeight;

    sum += l.x * edgesC.x;  sumWeight += edgesC.x;
    sum += r.x * edgesC.y;  sumWeight += edgesC.y;
    sum += t.x * edgesC.z;  sumWeight += edgesC.z;
    sum += b.x * edgesC.w;  sumWeight += edgesC.w;
    sum += tl.x * weightTL; sumWeight += weightTL;
    sum += tr.x * weightTR; sumWeight += weightTR;
    sum += bl.x * weightBL; sumWeight += weightBL;
    sum += br.x * weightBR; sumWeight += weightBR;

    float ao = sum / sumWeight;
    if (uFinalApply != 0) ao *= OCCLUSION_TERM_SCALE;

    FragOcclusion = vec2(ao, c.y);
}

#else // TEMPORAL

uniform sampler2D uDepthTex;    //< Linear depth, level 0

float FetchDepth(ivec2 coord)
{
    return texelFetch(uDepthTex, clamp(coord, ivec2(0), gMaxCoord), 0).r;
}

/* 5x5 tent where every cell of the 4x4 pattern weighs the same, rejecting what leaves the local depth plane */
void main()
{
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);
    gMaxCoord = ivec2(F_RegionSize(uSourceTex)) - 1;

    vec2 c = Fetch(pixCoord);
    float scale = (uFinalApply != 0) ? OCCLUSION_TERM_SCALE : 1.0;

    // Denoise disabled (XeGTAO convention)
    if (uBlurBeta >= 1e4) {
        FragOcclusion = vec2(c.x * scale, c.y);
        return;
    }

    float zC = FetchDepth(pixCoord);
    float zL = FetchDepth(pixCoord + ivec2(-1,  0));
    float zR = FetchDepth(pixCoord + ivec2( 1,  0));
    float zT = FetchDepth(pixCoord + ivec2( 0,  1));
    float zB = FetchDepth(pixCoord + ivec2( 0, -1));

    // One-sided slopes, the flattest side does not cross an edge
    vec2 slope = vec2(
        (abs(zR - zC) < abs(zC - zL)) ? zR - zC : zC - zL,
        (abs(zT - zC) < abs(zC - zB)) ? zT - zC : zC - zB
    );

    const float TENT[5] = float[5](0.5, 1.0, 1.0, 1.0, 0.5);
    float tolerance = zC * 0.011;   // XeGTAO edge threshold, per pixel

    float sum = 0.0;
    float sumWeight = 0.0;

    for (int y = -2; y <= 2; y++) {
        for (int x = -2; x <= 2; x++) {
            ivec2 offset = ivec2(x, y);
            float z = FetchDepth(pixCoord + offset);
            float zPlane = zC + dot(vec2(offset), slope);
            float depthWeight = clamp(1.25 - abs(z - zPlane) / (tolerance * max(length(vec2(offset)), 1.0)), 0.0, 1.0);
            float weight = TENT[x + 2] * TENT[y + 2] * depthWeight;
            sum += Fetch(pixCoord + offset).x * weight;
            sumWeight += weight;
        }
    }

    FragOcclusion = vec2(sum / sumWeight * scale, c.y);
}

#endif // TEMPORAL

#endif // DENOISE
