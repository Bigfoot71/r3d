/* sponza.c -- Indirect lighting and screen space effects in the Sponza palace.
 *
 * Light does not stop at the first surface it hits, a sunlit floor lights the walls around it.
 * This indirect light is costly to simulate, r3d offers approximations that can be combined:
 *   - Probes: capture the surroundings from a point, used as local ambient light and reflections
 *   - SSAO: darkens corners and creases, where ambient light hardly reaches
 *   - SSGI: bounce the light of what is on screen onto its neighbors
 *   - SSR: reflections of what is on screen
 *
 * "Screen space" (SS) effects only know the image, they are cheap,
 * but what is off-screen or hidden cannot contribute.
 */

#include <r3d/r3d.h>
#include "common.h"

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Sponza");
    SetTargetFPS(60);

    R3D_Init();
    R3D_Environment* env = R3D_GetEnvironment(NULL);
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_SMAA);
    R3D_SetTextureFilter(TEXTURE_FILTER_ANISOTROPIC_8X);

    R3D_Model sponza = R3D_LoadModel(RESOURCES_PATH "models/Sponza.glb");

    // --- Sky, sun and environment ---

    R3D_ProceduralSky skyParams = R3D_PROCEDURAL_SKY_BASE;
    skyParams.skyTopColor = (Color) {45, 95, 180, 255};
    skyParams.skyHorizonColor = (Color) {190, 205, 220, 255};
    skyParams.groundHorizonColor = skyParams.skyHorizonColor;

    R3D_Cubemap sky = R3D_GenProceduralSky(512, skyParams);
    R3D_AmbientMap ambient = R3D_GenAmbientMap(sky, R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION);
    env->background.sky = sky;
    env->ambient.map = ambient;
    env->ambient.energy = 2.0f;

    // Most of the palace is in the shade. Like an eye, auto exposure adapts to the
    // brightness of what is seen, where a fixed exposure would be too dark or too bright
    env->autoExposure.enabled = true;
    env->autoExposure.minEV = -2.0f;
    env->autoExposure.maxEV = 2.0f;

    env->tonemap.mode = R3D_TONEMAP_AGX;
    env->bloom.mode = R3D_BLOOM_MIX;
    env->bloom.intensity = 0.1f;

    // A light haze: clear air only shows sun rays faintly
    env->volumetricFog.scatteringDensity = 0.004f;
    env->volumetricFog.absorptionDensity = 0.001f;
    env->volumetricFog.scatteringColor = (Color) {255, 235, 210, 255};
    env->volumetricFog.stepSize = 0.3f; // Finer than the default, for clean sun rays

    R3D_Light sun = R3D_CreateDirLight(Vector3Zero(), (Color) {255, 240, 220, 255}, 6.0f);
    sun.range = 30.0f;

    R3D_ShadowMap sunShadow = R3D_LoadShadowMap(R3D_LIGHT_DIR, 4096);
    sunShadow.depthBias = 0.03f;
    sunShadow.slopeBias = 0.08f;
    sunShadow.softness = 0.025f;

    // --- Probe ---
    // A probe captures its surroundings from one point. Within its box, this capture replaces
    // the sky as ambient light and reflections, the arcades receive the light bounced by the
    // sunlit courtyard. 'interior' (false here, the courtyard is open) would leave the sky out

    Vector3 center = Vector3Scale(Vector3Add(sponza.aabb.min, sponza.aabb.max), 0.5f);
    Vector3 size = Vector3Subtract(sponza.aabb.max, sponza.aabb.min);

    R3D_Probe probe = R3D_LoadProbe(R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION, center, size);
    probe.energy = env->ambient.energy;
    probe.bounces = 3;
    probe.captureOffset = Vector3Subtract((Vector3) {0, 3, 0}, center); // Low enough to see the arcades

    // --- Settings ---

    float sunYaw = 20.0f, sunPitch = 78.0f;
    bool probeOn = true;
    bool ssao = true, ssgi = true, ssr = false;
    float ssaoIntensity = 1.0f, ssgiIntensity = 1.0f;
    bool fog = true;
    int output = R3D_OUTPUT_SCENE;
    bool probeDirty = false;

    Camera3D camera = {
        .position = {9.5f, 1.6f, 0.0f},
        .target = {0.0f, 3.8f, 0.0f},
        .up = {0, 1, 0},
        .fovy = 60.0f,
    };

    while (!WindowShouldClose())
    {
        FlyCamera_Update(&camera, 4.0f);

        float yaw = sunYaw * DEG2RAD, pitch = sunPitch * DEG2RAD;
        sun.direction = (Vector3) {-cosf(pitch) * sinf(yaw), -sinf(pitch), -cosf(pitch) * cosf(yaw)};

        env->ssao.enabled = ssao;
        env->ssao.intensity = ssaoIntensity;
        env->ssgi.enabled = ssgi;
        env->ssgi.intensity = ssgiIntensity;
        env->ssr.enabled = ssr;
        env->volumetricFog.enabled = fog;
        R3D_SetOutputMode(NULL, output);

        BeginDrawing();

            R3D_Begin(camera);

                R3D_PushLightEx(sun, sunShadow, true);

                // The probe is captured once, then only when asked (here when the sun moves).
                // A capture renders the scene six times, 'sliced' spreads it over several frames
                if (probeOn)
                {
                    R3D_PushProbe(probe, probeDirty ? R3D_PROBE_UPDATE_SLICED : R3D_PROBE_UPDATE_NONE);
                    probeDirty = false;
                }

                R3D_DrawModel(sponza, Vector3Zero(), 1.0f);

            R3D_End();

            UI_Begin("SPONZA");
                UI_Section("Sun");
                probeDirty |= UI_Slider("Direction", &sunYaw, -180.0f, 180.0f);
                probeDirty |= UI_Slider("Height", &sunPitch, 10.0f, 90.0f);
                UI_Toggle("Volumetric fog", &fog);
                UI_Section("Indirect lighting");
                UI_Toggle("Probe", &probeOn);
                UI_Toggle("SSAO", &ssao);
                UI_Slider("SSAO intensity", &ssaoIntensity, 0.0f, 3.0f);
                UI_Toggle("SSGI", &ssgi);
                UI_Slider("SSGI intensity", &ssgiIntensity, 0.0f, 4.0f);
                UI_Toggle("SSR", &ssr);
                UI_Section("Debug");
                UI_Combo("Show", &output, "Scene;Albedo;Normal;ORM;Radiance;Specular;SSAO;SSGI;SSR;Bloom;DoF");
            UI_End();

            UI_Hint("Hold the right mouse button to look around, WASD to move");

        EndDrawing();
    }

    R3D_UnloadProbe(probe);
    R3D_UnloadShadowMap(sunShadow);
    R3D_UnloadAmbientMap(ambient);
    R3D_UnloadCubemap(sky);
    R3D_UnloadModel(sponza, true);
    R3D_Close();

    CloseWindow();

    return 0;
}
