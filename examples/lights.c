/* lights.c -- Hundreds of dynamic lights, shadows and volumetric fog.
 *
 * r3d supports three kinds of lights:
 *   - Directional: parallel rays coming from far away (sun, moon)
 *   - Spot: a cone from a point (flashlight, street lamp)
 *   - Omni: all directions from a point (bulb, fireball)
 *
 * Spot and omni lights have a range, the GPU only computes them where they reach,
 * which is why a scene can afford hundreds of them. Shadows are much more
 * expensive, so give shadow maps only to the lights that really need them.
 */

#include <r3d/r3d.h>
#include "common.h"

#define MAX_LIGHTS 1024
#define GRID 10

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Lights");
    SetTargetFPS(60);

    R3D_Init();
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_FXAA);

    // --- Night environment ---

    R3D_ENVIRONMENT_SET(background.color, (Color) {6, 8, 14, 255});
    R3D_ENVIRONMENT_SET(ambient.color, (Color) {12, 14, 24, 255});
    R3D_ENVIRONMENT_SET(tonemap.mode, R3D_TONEMAP_ACES);

    // Bloom makes the brightest pixels bleed into their neighbors, like a camera lens does
    R3D_ENVIRONMENT_SET(bloom.mode, R3D_BLOOM_MIX);
    R3D_ENVIRONMENT_SET(bloom.intensity, 0.04f);

    // Volumetric fog: the light scattered by the air becomes visible, as halos and rays.
    // Each light sets its share with 'fogEnergy'
    R3D_ENVIRONMENT_SET(volumetricFog.enabled, true);
    R3D_ENVIRONMENT_SET(volumetricFog.scatteringDensity, 0.02f);
    R3D_ENVIRONMENT_SET(volumetricFog.absortionDensity, 0.01f);

    // The fog is sampled every 'stepSize' units along each view ray, leaving a fine noise:
    // smaller steps make it fainter but cost more (the default, 1.0, shows in narrow cones)
    R3D_ENVIRONMENT_SET(volumetricFog.stepSize, 0.3f);

    // --- Scene ---

    R3D_Mesh ground = R3D_GenMeshPlane(80, 80, 1, 1);
    R3D_Material groundMat = R3D_GetDefaultMaterial();
    groundMat.albedo.color = (Color) {70, 70, 75, 255};
    groundMat.orm.roughness = 0.5f;

    R3D_Mesh pillar = R3D_GenMeshCube(0.6f, 4.0f, 0.6f);
    R3D_Material pillarMat = R3D_GetDefaultMaterial();
    pillarMat.albedo.color = (Color) {200, 195, 185, 255};
    pillarMat.orm.roughness = 0.7f;

    // Instancing draws many copies of a mesh in one call, each with its own position.
    // The positions live in a GPU buffer, filled once since the pillars never move
    R3D_InstanceBuffer pillars = R3D_LoadInstanceBuffer(GRID * GRID, R3D_INSTANCE_POSITION);
    Vector3* pillarPositions = R3D_MapInstances(pillars, R3D_INSTANCE_POSITION, false);
    for (int i = 0; i < GRID * GRID; i++)
    {
        pillarPositions[i] = (Vector3) {((i % GRID) - GRID / 2) * 5.0f + 2.5f, 1.5f, ((i / GRID) - GRID / 2) * 5.0f + 2.5f};
    }
    R3D_UnmapInstances(pillars, R3D_INSTANCE_POSITION);

    // --- Omni lights, with a small glowing sphere to show where they are ---

    R3D_Light lights[MAX_LIGHTS];
    Vector3 lightSeeds[MAX_LIGHTS];
    for (int i = 0; i < MAX_LIGHTS; i++)
    {
        Color color = ColorFromHSV((float)GetRandomValue(0, 360), 0.6f, 1.0f);
        lights[i] = R3D_CreateOmniLight(Vector3Zero(), 5.0f, color, 2.0f);
        lights[i].fogEnergy = 0.5f;
        lightSeeds[i] = (Vector3) {(float)GetRandomValue(0, 1000), (float)GetRandomValue(0, 1000), (float)GetRandomValue(0, 1000)};
    }

    // An unlit material ignores lighting and shows its color as is,
    // each sphere takes the color of its light from its instance color
    R3D_Mesh bulb = R3D_GenMeshSphere(0.08f, 8, 16);
    R3D_Material bulbMat = R3D_GetDefaultMaterial();
    bulbMat.unlit = true;

    R3D_InstanceBuffer bulbs = R3D_LoadInstanceBuffer(MAX_LIGHTS, R3D_INSTANCE_POSITION | R3D_INSTANCE_COLOR);

    // --- Lights with shadows ---

    R3D_Light moon = R3D_CreateDirLight((Vector3) {0.4f, -1, 0.3f}, (Color) {120, 140, 200, 255}, 0.3f);
    R3D_ShadowMap moonShadow = R3D_LoadShadowMap(R3D_LIGHT_DIR);

    R3D_Light spot = R3D_CreateSpotLight((Vector3) {0, 12, 0}, (Vector3) {0, -1, 0}, 40.0f, (Color) {255, 230, 190, 255}, 6.0f);
    spot.outerCutOff = 18.0f;   // Cone angle, in degrees
    spot.innerCutOff = 12.0f;   // Full intensity inside this angle, fading to the outer one
    spot.fogEnergy = 2.0f;
    R3D_ShadowMap spotShadow = R3D_LoadShadowMap(R3D_LIGHT_SPOT);

    // --- Settings ---

    int lightCount = 128;
    float lightRange = 5.0f;
    float lightEnergy = 2.0f;
    bool animate = true;
    bool moonOn = true;
    bool spotOn = true;
    float softness = 2.0f;
    bool fog = true;
    float fogDensity = 0.02f;
    float time = 0.0f;

    OrbitCamera orbit = {.target = {0, 1, 0}, .distance = 24, .yaw = 35, .pitch = 25, .autoSpeed = 4};

    while (!WindowShouldClose())
    {
        Camera3D camera = OrbitCamera_Update(&orbit);
        if (animate) time += GetFrameTime();

        // Move the lights along smooth pseudo random paths
        Vector3* bulbPositions = R3D_MapInstances(bulbs, R3D_INSTANCE_POSITION, true);
        Color* bulbColors = R3D_MapInstances(bulbs, R3D_INSTANCE_COLOR, true);
        for (int i = 0; i < lightCount; i++)
        {
            Vector3 s = lightSeeds[i];
            lights[i].position = (Vector3) {
                28.0f * sinf(0.05f * time + s.x),
                0.6f + 1.5f * (0.5f + 0.5f * sinf(0.7f * time + s.y)),
                28.0f * sinf(0.04f * time + s.z)
            };
            lights[i].range = lightRange;
            lights[i].energy = lightEnergy;
            bulbPositions[i] = lights[i].position;
            bulbColors[i] = lights[i].color;
        }
        R3D_UnmapInstances(bulbs, R3D_INSTANCE_POSITION | R3D_INSTANCE_COLOR);

        // The spot sweeps the scene like a searchlight
        spot.direction = Vector3Normalize((Vector3) {8.0f * cosf(0.3f * time), -12.0f, 8.0f * sinf(0.3f * time)});
        moonShadow.softness = spotShadow.softness = softness;

        R3D_ENVIRONMENT_SET(volumetricFog.enabled, fog);
        R3D_ENVIRONMENT_SET(volumetricFog.scatteringDensity, fogDensity);

        BeginDrawing();

            R3D_Begin(camera);

                // Both shadows change every frame, the moon's follows the camera, the spot moves
                if (moonOn) R3D_PushLightEx(moon, moonShadow, true);
                if (spotOn) R3D_PushLightEx(spot, spotShadow, true);

                // Lights without shadow are pushed with R3D_PushLight()
                for (int i = 0; i < lightCount; i++)
                {
                    R3D_PushLight(lights[i]);
                }

                R3D_DrawMesh(ground, groundMat, Vector3Zero(), 1.0f);
                R3D_DrawMeshInstanced(pillar, pillarMat, pillars, GRID * GRID);
                R3D_DrawMeshInstanced(bulb, bulbMat, bulbs, lightCount);

            R3D_End();

            UI_Begin("LIGHTS");
                UI_Section("Omni lights");
                UI_SliderInt("Count", &lightCount, 0, MAX_LIGHTS);
                UI_Slider("Range", &lightRange, 1.0f, 15.0f);
                UI_Slider("Energy", &lightEnergy, 0.0f, 10.0f);
                UI_Toggle("Animate", &animate);
                UI_Section("Shadow casters");
                UI_Toggle("Moon (directional)", &moonOn);
                UI_Toggle("Searchlight (spot)", &spotOn);
                UI_Slider("Shadow softness", &softness, 0.0f, 8.0f);
                UI_Section("Volumetric fog");
                UI_Toggle("Enabled", &fog);
                UI_Slider("Density", &fogDensity, 0.0f, 0.1f);
            UI_End();

        EndDrawing();
    }

    R3D_UnloadShadowMap(spotShadow);
    R3D_UnloadShadowMap(moonShadow);
    R3D_UnloadInstanceBuffer(bulbs);
    R3D_UnloadInstanceBuffer(pillars);
    R3D_UnloadMesh(bulb);
    R3D_UnloadMesh(pillar);
    R3D_UnloadMesh(ground);
    R3D_Close();

    CloseWindow();

    return 0;
}
