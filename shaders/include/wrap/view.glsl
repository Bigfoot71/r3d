/* view.glsl -- View helpers wrapping UBO and LIB for direct use in shaders.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "../ubo/frame.glsl"
#include "../ubo/view.glsl"
#include "../lib/math.glsl"

vec3 V_GetViewPosition(vec2 texCoord, float linearDepth)
{
    vec2 ndc = texCoord * 2.0 - 1.0;

    if (uView.projMode == V_PROJ_ORTHO)
    {
        vec2 xyScale = vec2(1.0 / uView.proj[0][0], 1.0 / uView.proj[1][1]);
        return vec3(ndc * xyScale, -linearDepth);
    }

    float tanHalfFov = 1.0 / uView.proj[1][1];
    vec3 viewRay = vec3(ndc.x * tanHalfFov * uView.aspect, ndc.y * tanHalfFov, -1.0);

    return viewRay * linearDepth;
}

vec3 V_GetViewPosition(sampler2D texLinearDepth, vec2 screenCoord)
{
    float linearDepth = textureLod(texLinearDepth, F_TexCoordClamped(texLinearDepth, screenCoord), 0.0).r;
    return V_GetViewPosition(screenCoord, linearDepth);
}

vec3 V_GetViewPosition(sampler2D texLinearDepth, ivec2 pixCoord)
{
    vec2 texCoord = (vec2(pixCoord) + 0.5) / F_RegionSize(texLinearDepth);
    float linearDepth = texelFetch(texLinearDepth, pixCoord, 0).r;
    return V_GetViewPosition(texCoord, linearDepth);
}

vec3 V_GetWorldPosition(vec3 viewPosition)
{
    return (uView.invView * vec4(viewPosition, 1.0)).xyz;
}

vec3 V_GetWorldPosition(vec2 texCoord, float linearDepth)
{
    vec3 viewPosition = V_GetViewPosition(texCoord, linearDepth);
    return V_GetWorldPosition(viewPosition);
}

vec3 V_GetWorldPosition(sampler2D texLinearDepth, vec2 screenCoord)
{
    float linearDepth = textureLod(texLinearDepth, F_TexCoordClamped(texLinearDepth, screenCoord), 0.0).r;
    return V_GetWorldPosition(screenCoord, linearDepth);
}

vec3 V_GetWorldPosition(sampler2D texLinearDepth, ivec2 pixCoord)
{
    vec2 texCoord = (vec2(pixCoord) + 0.5) / F_RegionSize(texLinearDepth);
    float linearDepth = texelFetch(texLinearDepth, pixCoord, 0).r;
    return V_GetWorldPosition(texCoord, linearDepth);
}

vec3 V_GetViewNormal(vec3 worldNormal)
{
    return normalize(mat3(uView.view) * worldNormal);
}

vec3 V_GetViewNormal(vec2 encWorldNormal)
{
    vec3 worldNormal = M_DecodeOctahedral(encWorldNormal);
    return V_GetViewNormal(worldNormal);
}

vec3 V_GetViewNormal(sampler2D texNormal, vec2 screenCoord)
{
    vec2 encWorldNormal = textureLod(texNormal, F_TexCoordClamped(texNormal, screenCoord), 0.0).rg;
    return V_GetViewNormal(encWorldNormal);
}

vec3 V_GetViewNormal(sampler2D texNormal, ivec2 pixCoord)
{
    vec2 encWorldNormal = texelFetch(texNormal, pixCoord, 0).rg;
    return V_GetViewNormal(encWorldNormal);
}

vec3 V_GetWorldNormal(sampler2D texNormal, vec2 screenCoord)
{
    vec2 encWorldNormal = textureLod(texNormal, F_TexCoordClamped(texNormal, screenCoord), 0.0).rg;
    return M_DecodeOctahedral(encWorldNormal);
}

vec3 V_GetWorldNormal(sampler2D texNormal, ivec2 pixCoord)
{
    vec2 encWorldNormal = texelFetch(texNormal, pixCoord, 0).rg;
    return M_DecodeOctahedral(encWorldNormal);
}

/* Linear depth change per screen unit along the plane of the pixel */
vec2 V_GetDepthGradient(vec2 texCoord, float linearDepth, vec3 viewNormal)
{
    const float EPS = 1e-3;
    vec3 P = V_GetViewPosition(texCoord, linearDepth);

    vec2 gradient;
    for (int i = 0; i < 2; i++)
    {
        vec2 uv = texCoord;
        uv[i] += EPS;

        vec3 origin = V_GetViewPosition(uv, 0.0);
        vec3 dir = V_GetViewPosition(uv, 1.0) - origin;

        float NoD = dot(viewNormal, dir);
        NoD = (NoD < 0.0 ? -1.0 : 1.0) * max(abs(NoD), 1e-3);

        float t = dot(viewNormal, P - origin) / NoD;
        gradient[i] = (t - linearDepth) / EPS;
    }

    return clamp(gradient, vec2(-4.0 * linearDepth), vec2(4.0 * linearDepth));
}

vec2 V_ViewToScreen(vec3 viewPosition)
{
    vec4 clipPos = uView.proj * vec4(viewPosition, 1.0);
    return (clipPos.xy / clipPos.w) * 0.5 + 0.5;
}
