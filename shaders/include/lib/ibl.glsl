/* ibl.glsl -- Image based lighting functions with explicit parameters, no UBO dependency.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

float IBL_GetSpecularOcclusion(float NoV, float ao, float roughness)
{
    // Lagarde method: https://seblagarde.wordpress.com/wp-content/uploads/2015/07/course_notes_moving_frostbite_to_pbr_v32.pdf
    return clamp(pow(NoV + ao, exp2(-16.0 * roughness - 1.0)) - 1.0 + ao, 0.0, 1.0);
}

/*
 * Irradiance divided by PI, from the L2 spherical harmonics stored in a row of 7 texels:
 *   0-2: linear and constant terms of each channel
 *   3-5: quadratic terms xy, yz, zz, zx of each channel
 *   6: quadratic term xx - yy
 */
vec3 IBL_SampleIrradiance(sampler2D irradiance, int row, vec3 N)
{
    vec4 a[3], b[3];
    for (int i = 0; i < 3; i++)
    {
        a[i] = texelFetch(irradiance, ivec2(i, row), 0);
        b[i] = texelFetch(irradiance, ivec2(i + 3, row), 0);
    }
    vec3 c = texelFetch(irradiance, ivec2(6, row), 0).rgb;

    vec4 n1 = vec4(N, 1.0);
    vec4 n2 = vec4(N.xy * N.yz, N.z * N.z, N.z * N.x);
    vec3 result = vec3(dot(a[0], n1), dot(a[1], n1), dot(a[2], n1));
    result += vec3(dot(b[0], n2), dot(b[1], n2), dot(b[2], n2));
    result += c * (N.x * N.x - N.y * N.y);

    // L2 alone is negative opposite to a small bright source. Its intensity is estimated from
    // the L1 and L2 terms in its direction, to add what L2 misses of its clamped cosine
    vec3 D = a[0].xyz * 0.2126 + a[1].xyz * 0.7152 + a[2].xyz * 0.0722;
    D /= max(length(D), 1e-8);

    vec4 d2 = vec4(D.xy * D.yz, D.z * D.z - 1.0 / 3.0, D.z * D.x);
    vec3 l1 = vec3(dot(a[0].xyz, D), dot(a[1].xyz, D), dot(a[2].xyz, D));
    vec3 l2 = vec3(dot(b[0], d2), dot(b[1], d2), dot(b[2], d2)) + c * (D.x * D.x - D.y * D.y);
    vec3 intensity = 0.8 * max(min(2.0 * l1, 3.2 * l2), 0.0); //< Exact with 1.0 for a single source, 0.8 is better overall

    float NoD = dot(N, D);
    result += intensity * (max(NoD, 0.0) - ((0.46875 * NoD + 0.5) * NoD + 0.09375));

    return max(result, 0.0);
}

vec3 IBL_SamplePrefilter(samplerCubeArray prefilter, int index, vec3 R, float roughness, int numLevels)
{
    float mipLevel = roughness * float(numLevels - 1);
    return textureLod(prefilter, vec4(R, float(index)), mipLevel).rgb;
}

void IBL_MultiScattering(inout vec3 diff, inout vec3 spec, vec3 diffuse, vec3 F0, vec2 brdf, float NoV)
{
    // Adapted from Fdez-Aguera method without the roughness-dependent Fresnel
    // See: https://jcgt.org/published/0008/01/03/paper.pdf

    // Single scattering with standard Fresnel
    vec3 FssEss = F0 * brdf.x + brdf.y;

    // Multiple scattering, from Fdez-Aguera
    float Ess = brdf.x + brdf.y;
    float Ems = 1.0 - Ess;
    vec3 Favg = F0 + (1.0 - F0) / 21.0;
    vec3 FmsD = max(1.0 - (1.0 - Ess) * Favg, vec3(1e-6)); //< avoids division by zero in extreme F0/low roughness cases
    vec3 Fms = FssEss * Favg / FmsD;
    vec3 kD = diffuse * (1.0 - FssEss);

    // Compute final diffuse / specular
    diff *= (Fms * Ems + kD);
    spec *= FssEss;
}
