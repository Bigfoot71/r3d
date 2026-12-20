/* cubemap_irradiance.frag -- Irradiance cubemap generation fragment shader
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#version 330 core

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

uniform samplerCube uSourceTex;     //< Source cubemap, with mipmaps
uniform float uSourceLevel;         //< Level of the source to integrate
uniform int uSourceLevelSize;       //< Face size of that level

// ================================
// Helper Functions
// ================================

/* Adds the texel seen in a direction, weighted by its cosine, accumulated in 'w' */
void Accumulate(inout vec4 sum, vec3 N, vec3 L, float solidAngle)
{
    float weight = max(dot(N, L), 0.0) * solidAngle;
    sum += vec4(textureLod(uSourceTex, L, uSourceLevel).rgb, 1.0) * weight;
}

// ================================
// Main Function
// ================================

void main()
{
    vec3 N = normalize(vPosition);

    float texel = 2.0 / float(uSourceLevelSize);
    vec4 sum = vec4(0.0);

    for (int y = 0; y < uSourceLevelSize; y++)
    {
        for (int x = 0; x < uSourceLevelSize; x++)
        {
            vec2 p = (vec2(x, y) + 0.5) * texel - 1.0;
            float invLen = inversesqrt(1.0 + dot(p, p));
            vec3 d = vec3(p, 1.0) * invLen;
            float solidAngle = invLen * invLen * invLen;

            Accumulate(sum, N,  d.zyx, solidAngle);
            Accumulate(sum, N, -d.zyx, solidAngle);
            Accumulate(sum, N,  d.xzy, solidAngle);
            Accumulate(sum, N, -d.xzy, solidAngle);
            Accumulate(sum, N,  d.xyz, solidAngle);
            Accumulate(sum, N, -d.xyz, solidAngle);
        }
    }

    FragColor = vec4(sum.rgb / sum.w, 1.0);
}
