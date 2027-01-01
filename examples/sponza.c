/* sponza.c -- The Sponza palace by day, at sunset and at night.
 *
 * A complete scene: sun, lamps with shadows, volumetric fog, probes and screen space effects.
 */

#include <r3d/r3d.h>
#include "common.h"

#define LANTERN_COUNT   16
#define BRAZIER_COUNT   4
#define LAMP_COUNT      (LANTERN_COUNT + BRAZIER_COUNT)
#define PROBE_COUNT     10

typedef struct {
    float yaw, height;  // Direction of the sun or moon in degrees
    Color color;
    float energy;
} Mood;

static const Mood MOODS[] = {
    {205, 70, {255, 240, 220, 255}, 8.0f},  // Day
    {264, 32, {255, 150, 80, 255}, 7.0f},   // Sunset
    {205, 60, {140, 175, 255, 255}, 0.3f},  // Night
};

static void CreateLamps(R3D_Light* lamps)
{
    // Lanterns, along the galleries of both floors
    for (int i = 0; i < LANTERN_COUNT; i++)
    {
        const float x[] = {-9.4f, -3.0f, 3.0f, 9.4f}, y[] = {2.25f, 6.05f}, z[] = {-3.6f, 3.5f};
        Vector3 position = {x[i % 4], y[i / 8], z[i / 4 % 2]};
        lamps[i] = R3D_CreateOmniLight(position, 6.0f, (Color) {255, 195, 130, 255}, 0.8f);
    }

    // Braziers, around the courtyard
    const Vector3 braziers[] = {{4.4f, 1.3f, 1.4f}, {4.4f, 1.3f, -1.5f}, {-4.45f, 1.3f, 1.4f}, {-4.45f, 1.3f, -1.5f}};
    for (int i = 0; i < BRAZIER_COUNT; i++)
    {
        lamps[LANTERN_COUNT + i] = R3D_CreateOmniLight(braziers[i], 5.0f, (Color) {255, 150, 70, 255}, 1.2f);
    }

    for (int i = 0; i < LAMP_COUNT; i++)
    {
        lamps[i].falloff = 2.0f;
        lamps[i].fogEnergy = 0.5f;
    }
}

static R3D_Probe LoadProbe(Vector3 min, Vector3 max, Vector3 capture, float blend)
{
    Vector3 center = Vector3Lerp(min, max, 0.5f);
    R3D_Probe probe = R3D_LoadProbe(R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION, center, Vector3Subtract(max, min));
    probe.captureOffset = Vector3Subtract(capture, center);
    probe.cullMask = R3D_LAYER_01;
    probe.blend = blend;
    probe.bounces = 3;
    return probe;
}

// Where probes overlap the smallest one wins, then fades over its 'blend' distance
static void LoadProbes(R3D_Probe* probes)
{
    // Courtyard: 3x2 small boxes
    for (int i = 0; i < 6; i++)
    {
        float x = -7.4f + 4.9f * (i % 3);
        bool top = (i >= 3);
        probes[i] = LoadProbe((Vector3) {x, top ? 5.2f : -0.2f, -1.6f}, (Vector3) {x + 4.9f, top ? 10.4f : 5.2f, 1.5f}, (Vector3) {x + 2.45f, top ? 6.5f : 2.0f, 0}, 1.2f);
        probes[i].boxProjection = false; // Only useful when the box matches the walls
    }

    // Galleries: one long box per side
    probes[6] = LoadProbe((Vector3) {-11.25f, -0.2f, -5.25f}, (Vector3) {11.25f, 7.1f, -2.25f}, (Vector3) {0, 1.6f, -3.6f}, 2.4f);
    probes[7] = LoadProbe((Vector3) {-11.25f, -0.2f, 2.1f}, (Vector3) {11.25f, 7.1f, 5.25f}, (Vector3) {0, 1.6f, 3.5f}, 2.4f);
    probes[8] = LoadProbe((Vector3) {-11.25f, -0.2f, -5.25f}, (Vector3) {-7.8f, 7.1f, 5.25f}, (Vector3) {-9.3f, 1.6f, 0}, 2.4f);
    probes[9] = LoadProbe((Vector3) {7.8f, -0.2f, -5.25f}, (Vector3) {11.25f, 7.1f, 5.25f}, (Vector3) {9.3f, 1.6f, 0}, 2.4f);
}

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Sponza");
    SetTargetFPS(60);

    R3D_Init();
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_TAA);
    R3D_TextureSampler sampler = R3D_TEXTURE_SAMPLER_BASE;
    sampler.anisotropy = 8.0f;
    R3D_SetDefaultTextureSampler(sampler);

    R3D_Model sponza = R3D_LoadModel(RESOURCES_PATH "models/Sponza.glb");

    // --- Environment ---

    R3D_SkyShader* skyShader = R3D_LoadSkyShader(RESOURCES_PATH "shaders/sky.glsl");
    R3D_Cubemap sky = R3D_GenCustomSky(512, skyShader);
    R3D_AmbientMap ambient = R3D_GenAmbientMap(sky, R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION);

    R3D_Environment* env = R3D_GetEnvironment(NULL);
    env->background.sky = sky;
    env->ambient.map = ambient;

    env->ssao.enabled = true;
    env->ssgi.enabled = true;

    env->volumetricFog.enabled = true;
    env->volumetricFog.scatteringDensity = 0.004f;
    env->volumetricFog.absorptionDensity = 0.001f;
    env->volumetricFog.scatteringColor = (Color) {255, 235, 210, 255};
    env->volumetricFog.stepSize = 0.3f; // Smaller steps give cleaner sun rays

    // Adapts to the brightness of the image, like an eye
    env->autoExposure.enabled = true;
    env->autoExposure.minEV = -3.3f;
    env->autoExposure.maxEV = 2.0f;

    env->tonemap.mode = R3D_TONEMAP_AGX;
    env->bloom.mode = R3D_BLOOM_MIX;
    env->bloom.intensity = 0.1f;

    // --- Lights ---

    R3D_Light sun = R3D_CreateDirLight((Vector3) {0, -1, 0}, WHITE, 1.0f);
    sun.range = 30.0f;

    R3D_ShadowMap sunShadow = R3D_LoadShadowMap(R3D_LIGHT_DIR, 4096);
    sunShadow.depthBias = 0.03f;
    sunShadow.slopeBias = 0.08f;
    sunShadow.softness = 0.025f;

    R3D_Light lamps[LAMP_COUNT];
    R3D_ShadowMap lampShadows[LAMP_COUNT];
    CreateLamps(lamps);

    for (int i = 0; i < LAMP_COUNT; i++)
    {
        lampShadows[i] = R3D_LoadShadowMap(R3D_LIGHT_OMNI, 512);
        lampShadows[i].softness = 0.04f;
        lampShadows[i].cullMask = R3D_LAYER_01;
    }

    R3D_Probe probes[PROBE_COUNT];
    LoadProbes(probes);

    // --- Lanterns and flames ---
    // On their own layer, ignored by the probes and by the shadows of the lamps

    R3D_Mesh glass = R3D_GenMeshCylinderEx(0.06f, 0.09f, 0.2f, 6, 1, true, true);
    R3D_Mesh roof = R3D_GenMeshCylinderEx(0.13f, 0.02f, 0.08f, 6, 1, true, true);
    R3D_Mesh chain = R3D_GenMeshCylinder(0.008f, 0.7f, 6);
    R3D_Mesh flame = R3D_GenMeshQuad(0.34f, 0.5f, 1, 1, (Vector3) {0, 0, 1});
    glass.layerMask = roof.layerMask = chain.layerMask = flame.layerMask = R3D_LAYER_02;

    R3D_Material glassMat = R3D_MATERIAL_BASE;
    glassMat.emission.color = lamps[0].color;

    R3D_Material ironMat = R3D_MATERIAL_BASE;
    ironMat.albedo.color = (Color) {40, 36, 32, 255};
    ironMat.orm.roughness = 0.5f;
    ironMat.orm.metalness = 1.0f;

    R3D_Material flameMat = R3D_MATERIAL_BASE;
    flameMat.shader = R3D_LoadSurfaceShader(RESOURCES_PATH "shaders/fire.glsl");
    flameMat.billboardMode = R3D_BILLBOARD_Y_AXIS;
    flameMat.transparencyMode = R3D_TRANSPARENCY_BLEND;
    flameMat.blendMode = R3D_BLEND_ADDITIVE;
    flameMat.unlit = true;

    // --- Settings ---

    int mood = 0, output = R3D_OUTPUT_SCENE;
    float sunYaw = MOODS[0].yaw, sunHeight = MOODS[0].height;
    bool lampsOn = true, probesOn = true, skyDirty = true;
    R3D_ProbeUpdate probeUpdate = R3D_PROBE_UPDATE_NONE;

    Camera3D camera = {
        .position = {9.5f, 1.6f, 0.0f},
        .target = {0.0f, 3.4f, 0.0f},
        .up = {0, 1, 0},
        .fovy = 60.0f,
    };

    while (!WindowShouldClose())
    {
        FlyCamera_Update(&camera, 4.0f);

        float yaw = sunYaw * DEG2RAD, height = sunHeight * DEG2RAD;
        Vector3 toSun = {cosf(height) * sinf(yaw), sinf(height), cosf(height) * cosf(yaw)};
        sun.direction = Vector3Negate(toSun);
        sun.color = MOODS[mood].color;
        sun.energy = MOODS[mood].energy;

        if (skyDirty)
        {
            if (mood == 2) toSun = (Vector3) {0, -1, 0}; // Night: only the moon is up
            R3D_SetSkyShaderUniform(skyShader, "u_sun_dir", &toSun);
            R3D_UpdateCustomSky(&sky, skyShader);
            R3D_UpdateAmbientMap(ambient, sky);
            skyDirty = false;
        }

        glassMat.emission.energy = lampsOn ? 6.0f : 0.0f;
        R3D_SetOutputMode(NULL, output);

        BeginDrawing();

            R3D_Begin(camera);

                R3D_DrawModel(sponza, Vector3Zero(), 1.0f);
                R3D_PushLightEx(sun, sunShadow, true);

                for (int i = 0; i < LAMP_COUNT; i++)
                {
                    R3D_Light lamp = lamps[i];
                    bool lantern = (i < LANTERN_COUNT);

                    if (lantern)
                    {
                        R3D_DrawMesh(glass, glassMat, lamp.position, 1.0f);
                        R3D_DrawMesh(roof, ironMat, Vector3Add(lamp.position, (Vector3) {0, 0.14f, 0}), 1.0f);
                        R3D_DrawMesh(chain, ironMat, Vector3Add(lamp.position, (Vector3) {0, 0.53f, 0}), 1.0f);
                    }

                    if (!lampsOn) continue;
                    if (!lantern) R3D_DrawMesh(flame, flameMat, lamp.position, 1.0f);

                    float time = (float)GetTime();
                    float flicker = sinf(time * 9.0f + i * 2.4f) * sinf(time * 5.3f + i * 1.7f);
                    lamp.energy *= 1.0f + flicker * (lantern ? 0.03f : 0.15f);

                    // 'false': nothing moves around the lamps, their shadows are rendered only once
                    R3D_PushLightEx(lamp, lampShadows[i], false);
                }

                for (int i = 0; probesOn && i < PROBE_COUNT; i++)
                {
                    R3D_PushProbe(probes[i], probeUpdate);
                }
                if (probesOn) probeUpdate = R3D_PROBE_UPDATE_NONE;

            R3D_End();

            UI_Begin("SPONZA");
                UI_Section("Lighting");
                if (UI_Combo("Mood", &mood, "Day;Sunset;Night"))
                {
                    sunYaw = MOODS[mood].yaw;
                    sunHeight = MOODS[mood].height;
                    skyDirty = true;
                    probeUpdate = R3D_PROBE_UPDATE_FULL;
                }
                skyDirty |= UI_Slider("Sun direction", &sunYaw, 0.0f, 360.0f);
                skyDirty |= UI_Slider("Sun height", &sunHeight, 10.0f, 90.0f);
                bool lampsChanged = UI_Toggle("Lanterns and braziers", &lampsOn);
                UI_Toggle("Volumetric fog", &env->volumetricFog.enabled);
                UI_Section("Indirect lighting");
                UI_Toggle("Probes", &probesOn);
                UI_Toggle("SSAO", &env->ssao.enabled);
                UI_Toggle("SSGI", &env->ssgi.enabled);
                UI_Toggle("SSR", &env->ssr.enabled);
                UI_Section("Debug");
                UI_Combo("Show", &output, "Scene;Albedo;Normal;ORM;Radiance;Specular;SSAO;SSGI;SSR;Bloom;DoF");
            UI_End();

            // Probes keep their last capture, 'sliced' spreads a new one over several frames
            if ((skyDirty || lampsChanged) && probeUpdate == R3D_PROBE_UPDATE_NONE)
            {
                probeUpdate = R3D_PROBE_UPDATE_SLICED;
            }

            UI_Hint("Hold the right mouse button to look around, WASD to move, space and shift to go up and down");

        EndDrawing();
    }

    for (int i = 0; i < PROBE_COUNT; i++) R3D_UnloadProbe(probes[i]);
    for (int i = 0; i < LAMP_COUNT; i++) R3D_UnloadShadowMap(lampShadows[i]);
    R3D_UnloadShadowMap(sunShadow);
    R3D_UnloadSurfaceShader(flameMat.shader);
    R3D_UnloadMesh(flame);
    R3D_UnloadMesh(chain);
    R3D_UnloadMesh(roof);
    R3D_UnloadMesh(glass);
    R3D_UnloadAmbientMap(ambient);
    R3D_UnloadCubemap(sky);
    R3D_UnloadSkyShader(skyShader);
    R3D_UnloadModel(sponza, true);
    R3D_Close();

    CloseWindow();

    return 0;
}
