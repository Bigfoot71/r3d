/* sky.glsl -- Sky shader: day/night sky with a sun and stars.
 *
 * A sky shader runs once per pixel of the sky cubemap, and only when the sky
 * is updated, not every frame. EYEDIR is the direction looked at.
 */

uniform vec3 u_sun_dir = vec3(0.0, 1.0, 0.0);  // Direction toward the sun

float Hash(vec3 p)
{
    p = fract(p * vec3(443.897, 441.423, 437.195));
    p += dot(p, p.yzx + 19.19);
    return fract((p.x + p.y) * p.z);
}

void fragment()
{
    vec3 dir = normalize(EYEDIR);
    float sunHeight = u_sun_dir.y;

    // Base gradient, from day blue to night blue
    float day = smoothstep(-0.15, 0.25, sunHeight);
    vec3 zenith = mix(vec3(0.005, 0.01, 0.03), vec3(0.08, 0.25, 0.75), day);
    vec3 horizon = mix(vec3(0.02, 0.03, 0.06), vec3(0.55, 0.70, 0.85), day);
    vec3 color = mix(horizon, zenith, pow(max(dir.y, 0.0), 0.5));

    // Warm glow around the sun when it is low
    float sunDot = max(dot(dir, u_sun_dir), 0.0);
    float sunset = 1.0 - smoothstep(0.0, 0.35, abs(sunHeight));
    color += vec3(1.0, 0.45, 0.15) * sunset * pow(sunDot, 6.0) * (1.0 - max(dir.y, 0.0));

    // Sun disk
    color += vec3(20.0, 17.0, 12.0) * smoothstep(0.9993, 0.9997, sunDot) * step(-0.05, sunHeight);

    // Stars, only at night and above the horizon
    float star = step(0.9985, Hash(floor(dir * 300.0)));
    color += vec3(star) * (1.0 - day) * step(0.0, dir.y);

    // Below the horizon: the open sea, darker when looking down
    vec3 sea = mix(vec3(0.005, 0.01, 0.02), vec3(0.02, 0.12, 0.18), day);
    if (dir.y < 0.0) color = mix(horizon * 0.6, sea, min(-dir.y * 6.0, 1.0));

    COLOR = color;
}
