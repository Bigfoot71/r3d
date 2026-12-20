/* ssgi.frag -- Screen space global illumination
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// Adapted from SSVGI by Alexander Sannikov, available in his LegitEngine repository:
// SEE: https://github.com/Raikiri/LegitEngine/tree/master/bin/data/Shaders/glsl/SSVGI
// Modified: same surface rejection, distance and normal fades, a-trous denoiser after the resolve

#version 330 core

// ================================
// Constants
// ================================

const float MIP_LEVEL_OFFSET = -2.0;        //< LegitEngine
const float MIP_LEVEL_SCALE = 0.5;          //< LegitEngine
const float SAME_SURFACE_DISTANCE = 0.03;
const float SAME_SURFACE_NORMAL = 0.95;

// ================================
// Includes
// ================================

#include <wrap/view.glsl>
#include <lib/color.glsl>
#include <lib/math.glsl>
#include <ubo/env.glsl>

// ================================
// Common
// ================================

out vec4 FragColor;     //< Tonemapped indirect light, visibility

#define OFFSCREEN(c, size) (any(lessThan(c, ivec2(0))) || any(greaterThanEqual(c, size)))

// ================================
// Integration Pass
// ================================

#if defined(INTEGRATE)

uniform sampler2D uRadianceTex;
uniform sampler2D uDepthTex;        //< Averaged mip chain
uniform sampler2D uNormalTex;

uniform float uMaxLevel;
uniform float uRadianceMaxLevel;

// Analytically integrates dot(N,w)*sin(th) over the horizon
// arc [h0, h1] in the slice plane defined by eyeDir and tangent
float HorizonContribution(float NdotE, float NdotT, float h0, float h1)
{
    return 0.25 * NdotE * (cos(2.0 * h0) - cos(2.0 * h1))
         + 0.25 * NdotT * (2.0 * (h1 - h0) - sin(2.0 * h1) + sin(2.0 * h0));
}

void main()
{
    vec2 viewport = F_RegionSize(uDepthTex);
    vec2 invViewport = 1.0 / viewport;
    vec2 invDepthSize = 1.0 / vec2(textureSize(uDepthTex, 0));
    vec2 invRadianceSize = 1.0 / vec2(textureSize(uRadianceTex, 0));
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);

    float depth = texelFetch(uDepthTex, pixCoord, 0).r;
    vec3 viewPos = V_GetViewPosition(gl_FragCoord.xy * invViewport, depth);
    vec3 viewNorm = V_GetViewNormal(uNormalTex, pixCoord);
    vec3 eyeDir = normalize(-viewPos);
    float NdotE = dot(viewNorm, eyeDir);

    // 4x4 pattern of angle and step offsets, LegitEngine
    ivec2 pattern = pixCoord & 3;
    vec2 offsets = M_Hammersley(uint(pattern.x + 4 * pattern.y), 16u);

    int sliceCount = max(uSsgi.sliceCount, 1);
    float sliceStep = M_TAU / float(sliceCount);
    float sliceWeight = 2.0 / float(sliceCount);

    float startStep = viewport.x / 1000.0;
    float stepGrowth = sliceStep + 1.0;
    float invLogStepGrowth = 1.0 / log(stepGrowth);

    vec3 gi = vec3(0.0);
    float visible = 0.0;
    float hemisphere = 0.0;

    for (int slice = 0; slice < sliceCount; slice++)
    {
        float sliceAngle = sliceStep * (float(slice) + offsets.x);
        vec2 sliceDir = vec2(cos(sliceAngle), sin(sliceAngle));

        vec3 offsetPos = V_GetViewPosition((gl_FragCoord.xy + sliceDir * 0.1) * invViewport, depth);
        vec3 tangent = normalize(normalize(offsetPos) + eyeDir);
        float NdotT = dot(viewNorm, tangent);

        float horizonAngle = atan(NdotE, -NdotT);
        float sliceHemisphere = max(HorizonContribution(NdotE, NdotT, 0.0, horizonAngle), 0.0);
        float sliceOccluded = 0.0;

        vec2 t = mix((viewport - gl_FragCoord.xy) / sliceDir, -gl_FragCoord.xy / sliceDir, lessThan(sliceDir, vec2(0.0)));
        int stepCount = int(log(max(min(t.x, t.y), 1.0) / startStep) * invLogStepGrowth) + 1;

        vec3 giSlice = vec3(0.0);

        for (int i = 0; i < stepCount; i++)
        {
            float pixelDist = startStep * pow(stepGrowth, float(i) + offsets.y) + 1.0 - startStep;
            vec2 samplePix = gl_FragCoord.xy + sliceDir * pixelDist;

            float level = log2(max(sliceStep * (pixelDist - 1.0) * MIP_LEVEL_SCALE, 1e-6)) + MIP_LEVEL_OFFSET;

            float sampleDepth = textureLod(uDepthTex, samplePix * invDepthSize, clamp(level, 0.0, uMaxLevel)).r;
            vec3 sampleViewPos = V_GetViewPosition(samplePix * invViewport, sampleDepth);
            vec3 sampleNorm = V_GetViewNormal(uNormalTex, ivec2(samplePix));
            vec3 delta = sampleViewPos - viewPos;

            if (abs(dot(delta, viewNorm)) < SAME_SURFACE_DISTANCE && dot(sampleNorm, viewNorm) > SAME_SURFACE_NORMAL) continue;

            float sampleAngle = atan(dot(tangent, delta), dot(eyeDir, delta));
            if (sampleAngle >= horizonAngle) continue;

            float contrib = max(HorizonContribution(NdotE, NdotT, sampleAngle, horizonAngle), 0.0);
            horizonAngle = sampleAngle;

            vec2 edge = min(samplePix * invViewport, 1.0 - samplePix * invViewport);
            float edgeFade = smoothstep(0.0, uSsgi.edgeFade, min(edge.x, edge.y));

            float dist2 = dot(delta, delta);
            float distFade = 1.0 / (1.0 + dist2 * uSsgi.distanceFalloff);

            sliceOccluded += contrib * edgeFade * distFade;

            float facing = -dot(sampleNorm, delta * inversesqrt(max(dist2, 1e-8)));
            float normalFade = mix(1.0, smoothstep(0.0, 0.1, facing), uSsgi.normalRejection);

            vec3 radiance = textureLod(uRadianceTex, samplePix * invRadianceSize, clamp(level, 0.0, uRadianceMaxLevel)).rgb;
            giSlice += radiance * contrib * edgeFade * distFade * normalFade;
        }

        gi += giSlice * sliceWeight;
        visible += max(sliceHemisphere - sliceOccluded, 0.0);
        hemisphere += sliceHemisphere;
    }

    float visibility = (hemisphere > 1e-6) ? clamp(visible / hemisphere, 0.0, 1.0) : 1.0;
    FragColor = vec4(C_Tonemap(gi), visibility);
}

#endif // INTEGRATE

// ================================
// Resolve Pass
// ================================

#if defined(RESOLVE)

uniform sampler2D uSourceTex;
uniform sampler2D uDepthTex;
uniform sampler2D uNormalTex;

const float NORMAL_POWER = 8.0;
const float SLOPE_DAMPING = 1e-4;

// Linear fit of the light against the depth over the 4x4 pattern, after the LegitEngine denoiser
// Modified: normal weights, slope damping, result clamped to the window
void main()
{
    ivec2 size = ivec2(F_RegionSize(uSourceTex));
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);

    float centerDepth = texelFetch(uDepthTex, pixCoord, 0).r;
    vec3 centerNorm = V_GetViewNormal(uNormalTex, pixCoord);

    float sw = 0.0, sx = 0.0, sxx = 0.0;
    vec4 sy = vec4(0.0), sxy = vec4(0.0);
    vec4 lo = vec4(1e10), hi = vec4(-1e10);

    for (int y = -2; y < 2; y++)
    {
        for (int x = -2; x < 2; x++)
        {
            ivec2 c = pixCoord + ivec2(x, y);
            if (OFFSCREEN(c, size)) continue;

            float d = texelFetch(uDepthTex, c, 0).r;
            if (d >= uView.far) continue;

            vec4 v = texelFetch(uSourceTex, c, 0);
            float w = pow(max(dot(V_GetViewNormal(uNormalTex, c), centerNorm), 0.0), NORMAL_POWER) + 1e-4;
            float dx = d - centerDepth;

            sw += w; sx += w * dx; sxx += w * dx * dx;
            sy += w * v; sxy += w * dx * v;
            lo = min(lo, v); hi = max(hi, v);
        }
    }

    float invSw = 1.0 / sw;
    float variance = sxx - sx * sx * invSw;
    vec4 slope = (sxy - sx * sy * invSw) / (variance + SLOPE_DAMPING * centerDepth * centerDepth * sw);
    vec4 intercept = (sy - slope * sx) * invSw;

    FragColor = clamp(intercept, lo, hi);
}

#endif // RESOLVE

// ================================
// Blur Pass
// ================================

#if defined(BLUR)

uniform sampler2D uSourceTex;
uniform sampler2D uDepthTex;
uniform sampler2D uNormalTex;

uniform int uStepWidth;

const float NORMAL_SHARPNESS = 20.0;
const float DEPTH_SHARPNESS = 100.0;

const ivec2 OFFSETS[8] = ivec2[8](
    ivec2(-1,-1), ivec2(0,-1), ivec2(1,-1),
    ivec2(-1, 0),              ivec2(1, 0),
    ivec2(-1, 1), ivec2(0, 1), ivec2(1, 1)
);

const float WEIGHTS[8] = float[8](
    0.0625, 0.125, 0.0625,
    0.125,         0.125,
    0.0625, 0.125, 0.0625
);

void main()
{
    ivec2 size = ivec2(F_RegionSize(uSourceTex));
    ivec2 pixCoord = ivec2(gl_FragCoord.xy);
    float invStepWidth2 = 1.0 / float(uStepWidth * uStepWidth);

    vec3 cp = V_GetViewPosition(uDepthTex, pixCoord);
    vec3 cn = V_GetViewNormal(uNormalTex, pixCoord);

    vec4 result = texelFetch(uSourceTex, pixCoord, 0) * 0.25;
    float weightSum = 0.25;

    for (int i = 0; i < 8; i++)
    {
        ivec2 c = pixCoord + OFFSETS[i] * uStepWidth;
        if (OFFSCREEN(c, size)) continue;

        vec3 sp = V_GetViewPosition(uDepthTex, c);
        vec3 sn = V_GetViewNormal(uNormalTex, c);

        float planeDist = dot(sp - cp, cn);
        float normalDiff = dot(cn - sn, cn - sn) * invStepWidth2;

        float w = WEIGHTS[i] * exp(-normalDiff * NORMAL_SHARPNESS - planeDist * planeDist * DEPTH_SHARPNESS);

        result += texelFetch(uSourceTex, c, 0) * w;
        weightSum += w;
    }

    FragColor = result / max(weightSum, 1e-4);
}

#endif // BLUR
