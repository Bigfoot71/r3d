/* film.glsl -- Screen shader: vignette, film grain and a slight color fringe.
 *
 * Used at the FINAL stage, after anti-aliasing.
 * The grain and fringe would otherwise be smoothed out.
 */

uniform float u_vignette = 0.4;
uniform float u_grain = 0.02;

float Hash(vec2 p)
{
    return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453);
}

void fragment()
{
    // Chromatic aberration: red and blue are sampled a bit apart near the borders
    vec2 fromCenter = TEXCOORD - 0.5;
    vec2 shift = fromCenter * 0.004;
    vec3 color;
    color.r = SampleColor(TEXCOORD + shift).r;
    color.g = SampleColor(TEXCOORD).g;
    color.b = SampleColor(TEXCOORD - shift).b;

    // Vignette: darker corners
    float dist = length(fromCenter * vec2(ASPECT, 1.0));
    color *= 1.0 - u_vignette * smoothstep(0.4, 1.0, dist);

    // Grain changing every frame
    color += (Hash(vec2(PIXCOORD) + float(FRAME_INDEX % 64) * 7.31) - 0.5) * u_grain;

    COLOR = vec4(color, 1.0);
}
