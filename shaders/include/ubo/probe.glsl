/* probe.glsl -- Probe data structure and uniform block, filled for each view.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

struct Probe {
    vec4 invRotation;       //< World to box
    vec3 center;
    float blend;
    vec3 halfSize;
    float energy;
    vec3 capturePosition;
    bool boxProjection;
    int irradiance;         //< Layer of the map, -1 if none
    int prefilter;
};

// Only the probes in use are uploaded, the array must stay at the end
layout(std140) uniform ProbeBlock {
    int uNumProbes;
    int uNumPrefilterLevels;
    bool uUseAmbientMap;        //< False in the capture of an interior
    Probe uProbes[MAX_PROBES];  //< By priority
};
