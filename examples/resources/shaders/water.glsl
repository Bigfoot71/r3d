/* water.glsl -- Surface shader: animated waves on a transparent water plane.
 *
 * The vertex stage moves the vertices up and down, the fragment stage colors the surface.
 * Built-in variables in capitals (POSITION, NORMAL, ALBEDO...) are filled and read
 * by r3d around your code, see docs/shaders/surface_shader.md.
 */

// Only compile the variant for blended (transparent) lit objects
#pragma usage blend

uniform float u_wave_height = 0.15;

// Varyings pass values from the vertex stage to the fragment stage
varying float v_height;
varying vec3 v_to_camera;

// Sum of a few sine waves, returns the height and its slope along x and z
vec3 Waves(vec2 p, float time)
{
    const vec4 waves[3] = vec4[](  // direction (xy), frequency, speed
        vec4( 1.0,  0.3, 0.9, 1.3),
        vec4(-0.4,  1.0, 1.4, 1.7),
        vec4( 0.7, -0.6, 2.3, 2.1)
    );

    vec3 result = vec3(0.0);
    for (int i = 0; i < 3; i++)
    {
        vec2 dir = normalize(waves[i].xy);
        float phase = dot(p, dir) * waves[i].z + time * waves[i].w;
        float amplitude = 1.0 / (float(i) + 1.0);
        result.x += amplitude * sin(phase);
        result.yz += amplitude * waves[i].z * cos(phase) * dir;
    }
    return result / 1.8;
}

void vertex()
{
    vec3 w = Waves(POSITION.xz, TIME);

    POSITION.y += w.x * u_wave_height;

    // The normal must follow the waves or the lighting stays flat
    NORMAL = normalize(vec3(-w.y * u_wave_height, 1.0, -w.z * u_wave_height));

    v_height = w.x;
    vec3 world = (MATRIX_MODEL * vec4(POSITION, 1.0)).xyz;
    v_to_camera = MATRIX_INV_VIEW[3].xyz - world;
}

void fragment()
{
    vec3 deep = vec3(0.0, 0.05, 0.12);
    vec3 shallow = vec3(0.0, 0.25, 0.30);
    ALBEDO = mix(deep, shallow, 0.5 + 0.5 * v_height);

    // Water is more transparent when seen from above and more opaque at grazing angles
    float facing = abs(dot(normalize(v_to_camera), NORMAL));
    ALPHA = mix(0.95, 0.35, facing);

    ROUGHNESS = 0.05;
    METALNESS = 0.0;
    SPECULAR = 0.5;
}
