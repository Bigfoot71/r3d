/* irradiance_sh.frag -- Projects a cubemap into L2 spherical harmonics.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#version 330 core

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

/*
 * Value of the output texel for a direction, see IBL_SampleIrradiance() for the layout.
 * The factors include the cosine lobe, see Ramamoorthi and Hanrahan
 * "An Efficient Representation for Irradiance Environment Maps"
 */
vec4 Project(int texel, vec3 L)
{
    vec3 radiance = textureLod(uSourceTex, L, uSourceLevel).rgb;
    float z2 = 3.0 * L.z * L.z - 1.0;

    if (texel < 3) return radiance[texel] * vec4(2.0 * L, 1.0 - 0.3125 * z2);
    if (texel < 6) return radiance[texel - 3] * vec4(3.75 * L.xy * L.yz, 0.9375 * z2, 3.75 * L.z * L.x);
    return vec4(radiance * 0.9375 * (L.x * L.x - L.y * L.y), 0.0);
}

// ================================
// Main Function
// ================================

void main()
{
    int index = int(gl_FragCoord.x);

    float texel = 2.0 / float(uSourceLevelSize);
    vec4 sum = vec4(0.0);
    float weight = 0.0;

    for (int y = 0; y < uSourceLevelSize; y++)
    {
        for (int x = 0; x < uSourceLevelSize; x++)
        {
            vec2 p = (vec2(x, y) + 0.5) * texel - 1.0;
            float invLen = inversesqrt(1.0 + dot(p, p));
            vec3 d = vec3(p, 1.0) * invLen;
            float solidAngle = invLen * invLen * invLen;

            vec4 faces = Project(index, d.zyx) + Project(index, -d.zyx);
            faces += Project(index, d.xzy) + Project(index, -d.xzy);
            faces += Project(index, d.xyz) + Project(index, -d.xyz);

            sum += faces * solidAngle;
            weight += 6.0 * solidAngle;
        }
    }

    FragColor = sum / weight;
}
