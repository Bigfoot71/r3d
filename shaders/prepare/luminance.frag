#version 330 core

#include <ubo/frame.glsl>

noperspective in vec2 vTexCoord;

uniform sampler2D uSourceTex;

out float FragColor;

// The output covers the whole texture while the source is only valid over
// its rendered region, so the scene region is stretched over the output.
// This keeps the mipmap average restricted to rendered pixels.

void main()
{
    const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);
    const float EPSILON = 1e-4;

    vec2 texCoord = F_TexCoord(uSourceTex, vTexCoord);
    vec2 offset = 0.5 / vec2(textureSize(uSourceTex, 0));

    vec3 c0 = textureLod(uSourceTex, F_ClampTexCoord(uSourceTex, texCoord + vec2(-offset.x, -offset.y)), 0.0).rgb;
    vec3 c1 = textureLod(uSourceTex, F_ClampTexCoord(uSourceTex, texCoord + vec2( offset.x, -offset.y)), 0.0).rgb;
    vec3 c2 = textureLod(uSourceTex, F_ClampTexCoord(uSourceTex, texCoord + vec2(-offset.x,  offset.y)), 0.0).rgb;
    vec3 c3 = textureLod(uSourceTex, F_ClampTexCoord(uSourceTex, texCoord + vec2( offset.x,  offset.y)), 0.0).rgb;

    float l0 = max(dot(c0, LUMA), EPSILON);
    float l1 = max(dot(c1, LUMA), EPSILON);
    float l2 = max(dot(c2, LUMA), EPSILON);
    float l3 = max(dot(c3, LUMA), EPSILON);

    FragColor = 0.25 * (log(l0) + log(l1) + log(l2) + log(l3));
}
