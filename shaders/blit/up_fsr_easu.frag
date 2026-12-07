/* up_fsr_easu.frag -- AMD FidelityFX FSR 1 upscaling pass (EASU)
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// Edge adaptive upscaling to the output size, sharpened next by RCAS.
// Expects a tonemapped sRGB input in [0,1].

#version 330 core

#include <ubo/frame.glsl>

uniform sampler2D uSourceTex;
uniform vec2 uOutputSize;

out vec4 FragColor;

ivec2 gRegionMax;

/* Emulates gather4 with clamped fetches, only the rendered region is valid */
vec4 Gather(vec2 p, int c)
{
    ivec2 i0 = clamp(ivec2(floor(p * vec2(textureSize(uSourceTex, 0)) - 0.5)), ivec2(0), gRegionMax);
    ivec2 i1 = min(i0 + 1, gRegionMax);

    return vec4(
        texelFetch(uSourceTex, ivec2(i0.x, i1.y), 0)[c],
        texelFetch(uSourceTex, ivec2(i1.x, i1.y), 0)[c],
        texelFetch(uSourceTex, ivec2(i1.x, i0.y), 0)[c],
        texelFetch(uSourceTex, ivec2(i0.x, i0.y), 0)[c]
    );
}

#define FSR_EASU_F 1
vec4 FsrEasuRF(vec2 p) { return Gather(p, 0); }
vec4 FsrEasuGF(vec2 p) { return Gather(p, 1); }
vec4 FsrEasuBF(vec2 p) { return Gather(p, 2); }

#include <wrap/fsr.glsl>

void main()
{
    vec2 regionSize = F_RegionSize(uSourceTex);
    gRegionMax = ivec2(regionSize) - 1;

    uvec4 con0, con1, con2, con3;
    FsrEasuCon(con0, con1, con2, con3,
        regionSize.x, regionSize.y,
        vec2(textureSize(uSourceTex, 0)).x, vec2(textureSize(uSourceTex, 0)).y,
        uOutputSize.x, uOutputSize.y);

    vec3 color;
    FsrEasuF(color, uvec2(gl_FragCoord.xy), con0, con1, con2, con3);
    FragColor = vec4(color, 1.0);
}
