/* ambient.glsl -- Ambient light received by a surface, from the probes and the environment.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "../ubo/probe.glsl"
#include "../ubo/env.glsl"
#include "../lib/ibl.glsl"

/* Full inside the box, then fades over the blend distance */
float ProbeWeight(Probe probe, vec3 localP)
{
    vec3 outside = max(abs(localP) - probe.halfSize, 0.0);
    return clamp(1.0 - length(outside) / probe.blend, 0.0, 1.0);
}

/* Direction from the captured point to the wall of the box hit by the reflection */
vec3 ProbeBoxProjection(Probe probe, vec3 P, vec3 localP, vec3 R)
{
    vec3 localR = M_QuatRotate(probe.invRotation, R);
    vec3 side = mix(vec3(-1.0), vec3(1.0), greaterThanEqual(localR, vec3(0.0)));
    vec3 t = max(probe.halfSize - localP * side, 0.0) / max(abs(localR), 1e-6);
    return P + R * min(t.x, min(t.y, t.z)) - probe.capturePosition;
}

void ComputeAmbient(inout vec3 outDiff, inout vec3 outSpec, vec3 kD, vec3 orm, vec3 F0, vec3 P, vec3 N, vec3 V, float NoV, vec2 screenCoord, float linearDepth)
{
    float occlusion = orm.x;
    float roughness = orm.y;

    vec3 R = reflect(-V, N);

    vec3 diff = vec3(0.0);
    vec3 spec = vec3(0.0);

    // Each probe covers what the previous ones left, then the ambient light covers the rest
    float diffLeft = 1.0;
    float specLeft = 1.0;

    ivec2 probes = P_GetProbes(screenCoord, linearDepth);

    for (int i = 0; i < probes.y && max(diffLeft, specLeft) > 1e-3; i++)
    {
        Probe probe = P_GetProbe(C_GetIndex(probes.x + i));

        vec3 localP = M_QuatRotate(probe.invRotation, P - probe.center);
        float weight = ProbeWeight(probe, localP);
        if (weight <= 0.0) continue;

        if (probe.irradiance >= 0)
        {
            diff += diffLeft * weight * probe.energy * IBL_SampleIrradiance(uIrradianceTex, probe.irradiance, N);
            diffLeft *= 1.0 - weight;
        }

        if (probe.prefilter >= 0)
        {
            vec3 dir = probe.boxProjection ? ProbeBoxProjection(probe, P, localP, R) : R;
            spec += specLeft * weight * probe.energy * IBL_SamplePrefilter(uPrefilterTex, probe.prefilter, dir, roughness, uNumPrefilterLevels);
            specLeft *= 1.0 - weight;
        }
    }

    if (diffLeft > 0.0)
    {
        vec3 ambient = uAmbient.color.rgb;
        if (uUseAmbientMap && uAmbient.irradiance >= 0) ambient = IBL_SampleIrradiance(uIrradianceTex, uAmbient.irradiance, M_QuatRotate(uAmbient.rotation, N));
        diff += diffLeft * uAmbient.energy * ambient;
    }

    if (specLeft > 0.0 && uUseAmbientMap && uAmbient.prefilter >= 0)
    {
        spec += specLeft * IBL_SamplePrefilter(uPrefilterTex, uAmbient.prefilter, M_QuatRotate(uAmbient.rotation, R), roughness, uNumPrefilterLevels);
    }

    diff *= occlusion;
    spec *= IBL_GetSpecularOcclusion(NoV, occlusion, roughness);

    vec2 brdf = texture(uBrdfLutTex, vec2(NoV, roughness)).xy;
    IBL_MultiScattering(diff, spec, kD, F0, brdf, NoV);

    outDiff += diff;
    outSpec += spec;
}
