/* bloom.glsl -- Bloom helpers using the uniforms defined in 'ubo/env.glsl'
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "../ubo/env.glsl"

/* Keeps the part of the color above the threshold, with a soft knee */
vec3 BloomPrefilter(vec3 color)
{
    float brightness = max(color.r, max(color.g, color.b));
    float soft = clamp(brightness - uBloom.prefilter.y, 0.0, uBloom.prefilter.z);
    soft = soft * soft * uBloom.prefilter.w;
    float contribution = max(soft, brightness - uBloom.prefilter.x);
    return color * (contribution / max(brightness, 1e-5));
}
