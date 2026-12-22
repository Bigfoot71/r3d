/* fire.glsl -- Surface shader: a small flame drawn on a quad facing the camera.
 *
 * The material is additive, black pixels are invisible. Values above 1.0 glow with the bloom.
 */

#pragma usage unlit

uniform float u_energy = 4.0;

varying float v_seed;

float Hash(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float Noise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);

    return mix(mix(Hash(i), Hash(i + vec2(1, 0)), f.x),
               mix(Hash(i + vec2(0, 1)), Hash(i + vec2(1, 1)), f.x), f.y);
}

void vertex()
{
    // Makes each flame different
    v_seed = dot(MATRIX_MODEL[3].xyz, vec3(3.7, 1.3, 7.1));
}

void fragment()
{
    float x = TEXCOORD.x * 2.0 - 1.0;
    float y = 1.0 - TEXCOORD.y;

    // Rising noise, bends the top of the flame
    vec2 p = vec2(x * 2.0 + v_seed, y * 2.5 - TIME * 2.2);
    float n = 0.65 * Noise(p) + 0.35 * Noise(p * 2.3);
    x += (n - 0.5) * 1.3 * y;

    // Round at the bottom, narrow at the top
    float width = 0.75 * sqrt(clamp(y * 6.0, 0.0, 1.0)) * (1.0 - y);
    float heat = clamp(1.0 - abs(x) / max(width, 1e-3), 0.0, 1.0);
    heat *= smoothstep(0.0, 0.5, n + 0.6 - y);

    ALBEDO = vec3(1.0, 0.45 * heat, 0.12 * heat * heat) * heat * u_energy;
}
