/* dissolve.glsl -- Surface shader: makes a model vanish through noise with a burning edge.
 *
 * The model keeps its textures (read automatically before fragment()),
 * the shader only removes pixels and adds a glow.
 */

// Opaque lit objects, and the shadow pass so the shadow dissolves too
#pragma usage opaque shadow

uniform float u_amount = 0.0;                       // 0 = intact, 1 = fully dissolved
uniform vec3 u_edge_color = vec3(1.0, 0.35, 0.05);

varying vec3 v_local;

float Hash(vec3 p)
{
    p = fract(p * 0.3183099 + 0.1);
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

// Smooth 3D value noise in [0, 1]
float Noise(vec3 p)
{
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);

    return mix(mix(mix(Hash(i + vec3(0, 0, 0)), Hash(i + vec3(1, 0, 0)), f.x),
                   mix(Hash(i + vec3(0, 1, 0)), Hash(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(Hash(i + vec3(0, 0, 1)), Hash(i + vec3(1, 0, 1)), f.x),
                   mix(Hash(i + vec3(0, 1, 1)), Hash(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}

void vertex()
{
    // Local position, the pattern stays attached to the model when it moves
    v_local = POSITION;
}

void fragment()
{
    float n = 0.65 * Noise(v_local * 3.0) + 0.35 * Noise(v_local * 9.0);
    float edge = n - u_amount;

    // An alpha below the material alpha cutoff discards the pixel
    if (edge < 0.0) ALPHA = 0.0;

    // Glowing border just before the pixels disappear
    float burn = 1.0 - smoothstep(0.0, 0.06, edge);
    EMISSION += u_edge_color * burn * 6.0 * step(0.001, u_amount);
}
