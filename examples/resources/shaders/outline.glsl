/* outline.glsl -- Screen shader: dark outlines where the depth or the normal changes abruptly.
 *
 * A screen shader runs once per pixel of the image. It reads the rendered colors,
 * depths and normals with the Sample* and Fetch* helpers, see docs/shaders/screen_shader.md.
 */

uniform float u_thickness = 1.0;

void fragment()
{
    vec2 px = TEXEL_SIZE * u_thickness;

    // Depth edges, relative to the distance so far objects are not all outlined
    float depth = SampleDepth(TEXCOORD);
    float depthEdge = 0.0;
    depthEdge += abs(SampleDepth(TEXCOORD + vec2(px.x, 0.0)) - depth);
    depthEdge += abs(SampleDepth(TEXCOORD - vec2(px.x, 0.0)) - depth);
    depthEdge += abs(SampleDepth(TEXCOORD + vec2(0.0, px.y)) - depth);
    depthEdge += abs(SampleDepth(TEXCOORD - vec2(0.0, px.y)) - depth);
    depthEdge = smoothstep(0.05, 0.15, depthEdge / depth);

    // Normal edges, for creases within an object
    vec3 normal = SampleNormal(TEXCOORD);
    float normalEdge = 0.0;
    normalEdge += 1.0 - dot(normal, SampleNormal(TEXCOORD + vec2(px.x, 0.0)));
    normalEdge += 1.0 - dot(normal, SampleNormal(TEXCOORD + vec2(0.0, px.y)));
    normalEdge = smoothstep(0.3, 0.6, normalEdge);

    float edge = max(depthEdge, normalEdge);
    COLOR = vec4(SampleColor(TEXCOORD).rgb * (1.0 - 0.85 * edge), 1.0);
}
