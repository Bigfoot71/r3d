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

vec3 FaceDirection(int face, float a, float b)
{
    if (face == 0) return vec3( 1.0,   -b,   -a);
    if (face == 1) return vec3(-1.0,   -b,    a);
    if (face == 2) return vec3(   a,  1.0,    b);
    if (face == 3) return vec3(   a, -1.0,   -b);
    if (face == 4) return vec3(   a,   -b,  1.0);
    return vec3(-a, -b, -1.0);
}

// ================================
// Main Function
// ================================

void main()
{
    vec3 N = normalize(vPosition);

    float texel = 2.0 / float(uSourceLevelSize);
    vec3 irradiance = vec3(0.0);
    float weightSum = 0.0;

    for (int face = 0; face < 6; face++)
    {
        for (int y = 0; y < uSourceLevelSize; y++)
        {
            for (int x = 0; x < uSourceLevelSize; x++)
            {
                float a = (float(x) + 0.5) * texel - 1.0;
                float b = (float(y) + 0.5) * texel - 1.0;

                float invLen = inversesqrt(1.0 + a * a + b * b);
                vec3 L = FaceDirection(face, a, b) * invLen;

                float NoL = dot(N, L);
                if (NoL <= 0.0) continue;

                float weight = NoL * invLen * invLen * invLen;
                irradiance += textureLod(uSourceTex, L, uSourceLevel).rgb * weight;
                weightSum += weight;
            }
        }
    }

    FragColor = vec4(irradiance / weightSum, 1.0);
}
