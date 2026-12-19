/* taa.frag -- Temporal anti-aliasing and upscaling.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// Based on "High Quality Temporal Supersampling" (Karis, 2014) and "Temporal Reprojection
// Anti-Aliasing in INSIDE" (Pedersen, 2016). Modified: the current frame is reconstructed at
// the output pixel from its jittered samples, so the same pass anti-aliases and upscales.

#version 330 core

// ================================
// Constants
// ================================

#define BLEND_STILL     0.1     //< Weight of the current frame when still
#define BLEND_MOVING    0.25    //< Weight of the current frame when moving
#define MOVING_SPEED    2.0     //< Speed considered moving, in render pixels per frame
#define CORNERS_SPEED   0.125   //< Speed from which the corners of the neighborhood are ignored

// ================================
// Includes
// ================================

#include <ubo/frame.glsl>
#include <ubo/temporal.glsl>

// ================================
// In - Varyings
// ================================

noperspective in vec2 vTexCoord;

// ================================
// Samplers & Uniforms
// ================================

uniform sampler2D uSceneTex;        //< Current frame, render size
uniform sampler2D uHistoryTex;      //< Previous result, output size
uniform sampler2D uVelocityTex;     //< Render size
uniform sampler2D uDepthTex;        //< Hardware depth, render size

uniform vec2 uHistoryScale;         //< Output region of the history in texture UV
uniform vec2 uUpscale;              //< Output size / render size
uniform bool uHistoryValid;

// ================================
// Out - Fragments
// ================================

out vec4 FragColor;

// ================================
// Helper Functions
// ================================

vec3 RgbToYCoCg(vec3 c)
{
    return vec3(
        0.25 * c.r + 0.5 * c.g + 0.25 * c.b,
        0.5 * c.r - 0.5 * c.b,
        -0.25 * c.r + 0.5 * c.g - 0.25 * c.b
    );
}

vec3 YCoCgToRgb(vec3 c)
{
    return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

float Luma(vec3 c)
{
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

/* Clips 'q' toward the center of the box */
vec3 ClipBox(vec3 boxMin, vec3 boxMax, vec3 q)
{
    vec3 center = 0.5 * (boxMax + boxMin);
    vec3 extents = 0.5 * (boxMax - boxMin) + 1e-5;
    vec3 v = q - center;
    vec3 a = abs(v / extents);
    float m = max(a.x, max(a.y, a.z));
    return (m > 1.0) ? center + v / m : q;
}

/* Velocity of a pixel, from the camera motion when the geometry pass didn't write it */
vec2 Velocity(ivec2 pix)
{
    vec2 v = texelFetch(uVelocityTex, pix, 0).xy;
    if (v.x < 1e4) return v;

    float depth = texelFetch(uDepthTex, pix, 0).r;
    vec2 uv = (vec2(pix) + 0.5) * uFrame.texelSize;
    vec4 P = uTemporal.invViewProj * vec4(vec3(uv, depth) * 2.0 - 1.0, 1.0);

    return T_Velocity(uTemporal.viewProj * P, uTemporal.prevViewProj * P);
}

/* Catmull-Rom from 5 bilinear taps, corners dropped (Jimenez 2016), kept inside the history region */
vec4 SampleHistory(vec2 uv)
{
    vec2 texSize = vec2(textureSize(uHistoryTex, 0));
    vec2 texel = 1.0 / texSize;
    vec2 lo = 0.5 * texel, hi = uHistoryScale - 0.5 * texel;

    vec2 pos = uv * texSize;
    vec2 tc = floor(pos - 0.5) + 0.5;
    vec2 f = pos - tc;
    vec2 f2 = f * f;
    vec2 f3 = f2 * f;

    vec2 w0 = f2 - 0.5 * (f3 + f);
    vec2 w1 = 1.5 * f3 - 2.5 * f2 + 1.0;
    vec2 w3 = 0.5 * (f3 - f2);
    vec2 w2 = 1.0 - w0 - w1 - w3;
    vec2 w12 = w1 + w2;

    vec2 tc0 = clamp((tc - 1.0) * texel, lo, hi);
    vec2 tc3 = clamp((tc + 2.0) * texel, lo, hi);
    vec2 tc12 = clamp((tc + w2 / w12) * texel, lo, hi);

    vec4 c = vec4(0.0);
    c += textureLod(uHistoryTex, vec2(tc12.x, tc0.y),  0.0) * w12.x * w0.y;
    c += textureLod(uHistoryTex, vec2(tc0.x,  tc12.y), 0.0) * w0.x  * w12.y;
    c += textureLod(uHistoryTex, vec2(tc12.x, tc12.y), 0.0) * w12.x * w12.y;
    c += textureLod(uHistoryTex, vec2(tc3.x,  tc12.y), 0.0) * w3.x  * w12.y;
    c += textureLod(uHistoryTex, vec2(tc12.x, tc3.y),  0.0) * w12.x * w3.y;

    float wSum = w12.x * (w0.y + w12.y + w3.y) + (w0.x + w3.x) * w12.y;

    return max(c / wSum, vec4(0.0));
}

// ================================
// Main Function
// ================================

void main()
{
    vec2 uv = vTexCoord;
    vec2 pIn = uv * uFrame.screenSize;          //< Output pixel center in render pixels
    ivec2 center = ivec2(floor(pIn));
    ivec2 maxPix = ivec2(uFrame.screenSize) - 1;

    /* --- Velocity of the closest surface around, keeps the edges of moving objects --- */

    float closest = 1.0;
    ivec2 closestPix = clamp(center, ivec2(0), maxPix);

    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            ivec2 pix = clamp(center + ivec2(x, y), ivec2(0), maxPix);
            float depth = texelFetch(uDepthTex, pix, 0).r;
            if (depth < closest) closest = depth, closestPix = pix;
        }
    }

    vec2 velocity = Velocity(closestPix);
    vec2 prevUV = uv - velocity;
    float motion = clamp(length(velocity * uFrame.screenSize) / MOVING_SPEED, 0.0, 1.0);

    /* --- Current frame at the output pixel and neighborhood moments --- */

    vec4 current = vec4(0.0);
    vec3 m1 = vec3(0.0), m2 = vec3(0.0);
    float wSum = 0.0, wMax = 0.0, mSum = 0.0;
    float aMin = 1.0, aMax = 0.0;

    // The corners steady the still image, the cross alone limits the ghosting in motion
    float corners = 1.0 - min(motion * MOVING_SPEED / CORNERS_SPEED, 1.0);

    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            ivec2 pix = clamp(center + ivec2(x, y), ivec2(0), maxPix);
            vec4 c = texelFetch(uSceneTex, pix, 0);
            float wc = (x != 0 && y != 0) ? corners : 1.0;

            // Gaussian fit of Blackman-Harris, on the distance to the jittered sample in output pixels
            vec2 dIn = vec2(pix) + 0.5 - uTemporal.jitter - pIn;
            vec2 d = dIn * uUpscale;
            float w = exp(-2.29 * dot(d, d)) * wc;
            current += c * w;
            wSum += w;
            wMax = max(wMax, w);

            // Moments weighted around the output pixel, tighter when moving to limit ghosting
            float wm = exp(-mix(1.0, 3.0, motion) * dot(dIn, dIn)) * wc;
            vec3 ycocg = RgbToYCoCg(c.rgb);
            m1 += ycocg * wm;
            m2 += ycocg * ycocg * wm;
            mSum += wm;

            // Alpha of a transparent background, simply clamped
            aMin = min(aMin, c.a);
            aMax = max(aMax, c.a);
        }
    }

    current /= max(wSum, 1e-5);

    /* --- Reprojected history --- */

    bool inside = all(greaterThanEqual(prevUV, vec2(0.0))) && all(lessThanEqual(prevUV, vec2(1.0)));

    if (!uHistoryValid || !inside)
    {
        FragColor = current;
        return;
    }

    vec4 history = SampleHistory(prevUV * uHistoryScale);

    // Variance clipping in YCoCg
    vec3 mean = m1 / mSum;
    vec3 sigma = sqrt(max(m2 / mSum - mean * mean, 0.0));
    history.rgb = YCoCgToRgb(ClipBox(mean - sigma, mean + sigma, RgbToYCoCg(history.rgb)));
    history.a = clamp(history.a, aMin, aMax);

    /* --- Blend, the current frame weighs less when no sample is near the pixel --- */

    float alpha = mix(BLEND_STILL * wMax, BLEND_MOVING, motion);
    float wCurrent = alpha / (1.0 + Luma(current.rgb));
    float wHistory = (1.0 - alpha) / (1.0 + Luma(history.rgb));

    FragColor = (current * wCurrent + history * wHistory) / (wCurrent + wHistory);
}
