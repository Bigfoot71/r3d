/* frame.glsl -- Frame data structures and uniform block.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// Targets are allocated at the viewport capacity ('targetSize'), only the
// region of 'screenSize' pixels starting at the origin is rendered.
// Screen UV are [0,1] over that region, texture UV are [0,1] over the whole texture.

struct Frame {
    vec2 screenSize;    //< Render size in pixels
    vec2 texelSize;     //< 1.0 / screenSize
    vec2 targetSize;    //< Allocated size of the targets in pixels
    vec2 uvScale;       //< screenSize / targetSize
    float time;
    int frameIndex;
    float deltaTime;    //< Time since the last render of this viewport, 0 for the first one
    int jitterIndex;    //< Varies along the frames accumulated by a temporal pass, 0 without
};

layout(std140) uniform FrameBlock {
    Frame uFrame;
};

/* Size in pixels of the rendered region of 'tex', at its current base level */
vec2 F_RegionSize(sampler2D tex, int lod)
{
    // +1e-3: the region of a level is truncated, like the viewports set on the CPU
    return max(floor(vec2(textureSize(tex, lod)) * uFrame.uvScale + 1e-3), vec2(1.0));
}

vec2 F_RegionSize(sampler2D tex)
{
    return F_RegionSize(tex, 0);
}

/* Converts screen UV to texture UV of 'tex' */
vec2 F_TexCoord(sampler2D tex, vec2 screenCoord)
{
    return screenCoord * F_RegionSize(tex) / vec2(textureSize(tex, 0));
}

/* Clamps texture UV so that bilinear taps stay inside the rendered region */
vec2 F_ClampTexCoord(sampler2D tex, vec2 texCoord)
{
    vec2 size = vec2(textureSize(tex, 0));
    return clamp(texCoord, 0.5 / size, (F_RegionSize(tex) - 0.5) / size);
}

/* Converts screen UV to texture UV of 'tex', clamped to the rendered region */
vec2 F_TexCoordClamped(sampler2D tex, vec2 screenCoord)
{
    return F_ClampTexCoord(tex, F_TexCoord(tex, screenCoord));
}
