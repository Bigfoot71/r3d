/* probe.glsl -- Probe uniform block and access to the probes of the view.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./cluster.glsl"

// Texels of a probe
#define P_TEXELS            5

layout(std140) uniform ProbeBlock {
    ivec4 uProbeGrid;           //< xyz: cluster grid size (x = 0 means flat list), w: logarithmic slices
    ivec2 uProbeList;           //< Flat list: offset, count
    vec2 uProbeSlice;           //< Depth slice: (log(depth) or depth) * x + y
    int uProbeTable;            //< First entry of the grid in the cluster table
    int uProbeData;             //< First texel of the probes in the data
    int uNumPrefilterLevels;
    bool uUseProbeEnergy;       //< False in captures, bounces could diverge
    bool uUseAmbientMap;        //< False in the capture of an interior
};

struct Probe {
    vec4 invRotation;           //< World to box
    vec3 center;
    float blend;
    vec3 halfSize;
    float energy;
    vec3 capturePosition;
    bool boxProjection;
    int irradiance;             //< Row of the spherical harmonics, -1 if none
    int prefilter;              //< Layer of the cubemap, -1 if none
};

Probe P_GetProbe(int index)
{
    int texel = uProbeData + index * P_TEXELS;

    vec4 center = texelFetch(uClusterDataTex, texel + 1);
    vec4 halfSize = texelFetch(uClusterDataTex, texel + 2);
    vec4 capture = texelFetch(uClusterDataTex, texel + 3);
    vec4 maps = texelFetch(uClusterDataTex, texel + 4);

    Probe probe;
    probe.invRotation = texelFetch(uClusterDataTex, texel + 0);
    probe.center = center.xyz;
    probe.blend = center.w;
    probe.halfSize = halfSize.xyz;
    probe.energy = uUseProbeEnergy ? halfSize.w : 1.0;
    probe.capturePosition = capture.xyz;
    probe.boxProjection = (capture.w != 0.0);
    probe.irradiance = int(maps.x);
    probe.prefilter = int(maps.y);

    return probe;
}

/* List of the probes at a screen position, by priority: offset, count */
ivec2 P_GetProbes(vec2 screenCoord, float linearDepth)
{
    if (uProbeGrid.x == 0) return uProbeList;

    int slice = C_GetSlice(uProbeGrid, uProbeSlice, linearDepth);
    if (slice < 0 || slice >= uProbeGrid.z) return ivec2(0);

    ivec2 xy = C_GetTile(uProbeGrid, screenCoord);
    int cluster = xy.x + uProbeGrid.x * (xy.y + uProbeGrid.y * slice);
    return ivec2(texelFetch(uClusterTableTex, uProbeTable + cluster).rg);
}
