/* cluster.glsl -- Buffers shared by the lights and probes, read through the clusters of the view.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

uniform samplerBuffer uClusterDataTex;      //< Lights, shadow parameters, then probes
uniform usamplerBuffer uClusterTableTex;    //< Per cluster: list offset, counts
uniform usamplerBuffer uClusterIndexTex;    //< Indices of all the lists

/* Index of a light or probe from an entry of the index list */
int C_GetIndex(int entry)
{
    return int(texelFetch(uClusterIndexTex, entry).r);
}

/* Tile of a screen position */
ivec2 C_GetTile(ivec4 grid, vec2 screenCoord)
{
    return clamp(ivec2(screenCoord * vec2(grid.xy)), ivec2(0), grid.xy - 1);
}

/* Depth slice of a linear depth, may be outside [0, slice count) */
int C_GetSlice(ivec4 grid, vec2 slice, float linearDepth)
{
    float d = (grid.w != 0) ? log(max(linearDepth, 1e-6)) : linearDepth;
    return int(floor(d * slice.x + slice.y));
}
