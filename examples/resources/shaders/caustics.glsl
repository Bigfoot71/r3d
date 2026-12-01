/* caustics.glsl -- Surface shader used by a decal: light patterns on the sea floor.
 *
 * A decal is a box projecting its material onto the geometry inside it.
 * TEXCOORD is the position in the box seen from above, from 0 to the decal 'uvScale'.
 */

#pragma usage decal

uniform vec3 u_color = vec3(0.7, 0.95, 1.0);

vec2 Hash2(vec2 p)
{
    p = vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)));
    return fract(sin(p) * 43758.5453);
}

// Distance to the nearest border of a grid of moving cells (Voronoi pattern)
float CellBorder(vec2 p, float time)
{
    vec2 cell = floor(p);
    vec2 local = fract(p);
    float d1 = 8.0, d2 = 8.0;

    for (int y = -1; y <= 1; y++)
    for (int x = -1; x <= 1; x++)
    {
        vec2 offset = vec2(x, y);
        vec2 h = Hash2(cell + offset);
        vec2 point = offset + 0.5 + 0.4 * sin(time + 6.2831 * h);
        float d = length(point - local);

        if (d < d1) { d2 = d1; d1 = d; }
        else if (d < d2) { d2 = d; }
    }

    return d2 - d1;
}

void fragment()
{
    // Warp the coordinates so the cell borders become wavy
    vec2 p = TEXCOORD + 0.25 * sin(TEXCOORD.yx * 2.3 + TIME * 0.7);

    // Bright thin lines along the cell borders, like light focused by the waves
    float c = 1.0 - smoothstep(0.0, 0.15, CellBorder(p, TIME * 0.8));
    c *= c;

    // Far away, a cell covers a few pixels and its lines would shimmer: fade them out.
    // fwidth() tells how much 'p' changes from one pixel to the next
    c *= 1.0 - smoothstep(0.05, 0.2, length(fwidth(p)));

    // Outputs are blended by 'ALPHA', the lines add light, and the floor keeps its
    // color since the decal has 'applyColor' disabled
    EMISSION = u_color * c;
    ALPHA = c * 0.7;
}
