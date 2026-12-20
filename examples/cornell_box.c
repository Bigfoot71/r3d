/* cornell_box.c -- Indirect lighting in a Cornell box: SSAO, SSGI, SSR and a light probe, every setting exposed.
 *
 * Screen space effects only see what is on screen, what is off-screen or hidden does not exist for them.
 * A light probe sees the whole box from one point, but only as it was when it was captured.
 */

#include <r3d/r3d.h>
#include "common.h"

enum { EDIT_SSAO, EDIT_SSGI, EDIT_SSR };

static const R3D_OutputMode OUTPUTS[] = {
    R3D_OUTPUT_SCENE, R3D_OUTPUT_SSAO, R3D_OUTPUT_SSGI, R3D_OUTPUT_SSR,
    R3D_OUTPUT_ALBEDO, R3D_OUTPUT_NORMAL, R3D_OUTPUT_RADIANCE,
};

static R3D_Material MakeMaterial(Color color, float roughness, float metalness)
{
    R3D_Material material = R3D_GetDefaultMaterial();
    material.albedo.color = color;
    material.orm.roughness = roughness;
    material.orm.metalness = metalness;
    return material;
}

static R3D_Material MakeEmissive(Color color, float energy)
{
    R3D_Material material = MakeMaterial(BLACK, 1.0f, 0.0f);
    material.emission.color = color;
    material.emission.energy = energy;
    return material;
}

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Cornell box");
    SetTargetFPS(60);

    R3D_SetHint(R3D_HINT_SHADOW_SPOT_SIZE, 4096);
    R3D_Init();

    R3D_Environment* env = R3D_GetEnvironment(NULL);
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_SMAA);

    // --- Dim ambient light, the SSAO only darkens this one ---

    env->background.color = BLACK;
    env->ambient.color = (Color) {60, 60, 65, 255};

    env->tonemap.mode = R3D_TONEMAP_AGX;
    env->bloom.mode = R3D_BLOOM_MIX;
    env->bloom.intensity = 0.15f;
    env->bloom.threshold = 1.5f;

    // --- Cornell box: white floor, back and ceiling between a red and a green wall, open at the front ---

    R3D_Mesh wallX = R3D_GenMeshCube(0.1f, 5.6f, 5.6f);
    R3D_Mesh wallY = R3D_GenMeshCube(5.6f, 0.1f, 5.6f);
    R3D_Mesh wallZ = R3D_GenMeshCube(5.6f, 5.6f, 0.1f);

    R3D_Material floorMat = MakeMaterial((Color) {190, 190, 185, 255}, 0.2f, 0.0f);
    R3D_Material whiteMat = MakeMaterial((Color) {190, 190, 185, 255}, 0.9f, 0.0f);
    R3D_Material redMat = MakeMaterial((Color) {170, 30, 25, 255}, 0.9f, 0.0f);
    R3D_Material greenMat = MakeMaterial((Color) {35, 140, 40, 255}, 0.9f, 0.0f);

    // The ceiling plate glows on screen, the SSGI spreads it without any light
    R3D_Material plateMat = MakeEmissive((Color) {255, 235, 200, 255}, 8.0f);

    // --- Objects ---

    R3D_Mesh cube = R3D_GenMeshCube(1, 1, 1);

    // --- Light under the plate, the direct light the plate would give ---

    R3D_Light light = R3D_CreateSpotLight((Vector3) {0, 5.5f, 0}, (Vector3) {0, -1, 0}, 12.0f, (Color) {255, 235, 200, 255}, 14.0f);
    light.outerCutOff = 90.0f;
    light.innerCutOff = 30.0f;
    R3D_ShadowMap lightShadow = R3D_LoadShadowMap(R3D_LIGHT_SPOT);
    lightShadow.depthBias = 0.02f;
    lightShadow.slopeBias = 0.45f;
    lightShadow.softness  = 20.0f;

    // --- Light probe: it has the size of the box, interior leaves the background out ---

    R3D_Probe probe = R3D_LoadProbe(R3D_AMBIENT_ILLUMINATION, (Vector3) {0, 2.75f, 0}, (Vector3) {5.6f, 5.5f, 5.6f});
    probe.interior = true;
    probe.blend = 0.05f; // Less than the thickness of the walls, to not light them from the outside
    probe.bounces = 3;

    // --- Settings, the effects start from their defaults ---

    env->ssao = R3D_ENV_SSAO_BASE;
    env->ssgi = R3D_ENV_SSGI_BASE;
    env->ssr = R3D_ENV_SSR_BASE;
    env->ssao.enabled = true;
    env->ssgi.enabled = true;
    env->ssr.enabled = true;

    R3D_EnvSSAO ssao = env->ssao;
    R3D_EnvSSGI ssgi = env->ssgi;
    R3D_EnvSSR ssr = env->ssr;

    bool lightOn = true;
    bool probeOn = true;
    bool recapture = false;
    float lightEnergy = light.energy, ambientEnergy = 1.0f;
    float floorRoughness = floorMat.orm.roughness;
    float floorMetalness = floorMat.orm.metalness;
    int edit = EDIT_SSAO;
    int output = 0;

    OrbitCamera orbit = {.target = {-1.2f, 2.6f, 0}, .distance = 9, .yaw = 0, .pitch = 4, .autoSpeed = 0, .maxDistance = 20};

    while (!WindowShouldClose())
    {
        Camera3D camera = OrbitCamera_Update(&orbit);

        // Holding space turns off the edited effect, to compare with and without it
        bool compare = IsKeyDown(KEY_SPACE);
        env->ssao = ssao;
        env->ssgi = ssgi;
        env->ssr = ssr;
        if (compare && edit == EDIT_SSAO) env->ssao.enabled = false;
        if (compare && edit == EDIT_SSGI) env->ssgi.enabled = false;
        if (compare && edit == EDIT_SSR) env->ssr.enabled = false;

        light.energy = lightEnergy;
        env->ambient.energy = ambientEnergy;
        floorMat.orm.roughness = floorRoughness;
        floorMat.orm.metalness = floorMetalness;
        R3D_SetOutputMode(NULL, OUTPUTS[output]);

        BeginDrawing();

            R3D_Begin(camera);

                if (lightOn) R3D_PushLightEx(light, lightShadow, true);

                // The probe is captured once, then only when asked
                if (probeOn) R3D_PushProbe(probe, recapture ? R3D_PROBE_UPDATE_FULL : R3D_PROBE_UPDATE_NONE);
                recapture = false;

                // Box
                R3D_DrawMesh(wallY, floorMat, (Vector3) {0, -0.05f, 0}, 1.0f);
                R3D_DrawMesh(wallY, whiteMat, (Vector3) {0, 5.55f, 0}, 1.0f);
                R3D_DrawMesh(wallZ, whiteMat, (Vector3) {0, 2.75f, -2.85f}, 1.0f);
                R3D_DrawMesh(wallX, redMat, (Vector3) {-2.85f, 2.75f, 0}, 1.0f);
                R3D_DrawMesh(wallX, greenMat, (Vector3) {2.85f, 2.75f, 0}, 1.0f);
                R3D_DrawMeshEx(cube, plateMat, (Vector3) {0, 5.49f, 0}, QuaternionIdentity(), (Vector3) {1.4f, 0.02f, 1.1f});

                // Tall and short blocks, their contacts and corners show the SSAO
                R3D_DrawMeshEx(cube, whiteMat, (Vector3) {-0.9f, 1.65f, -0.9f}, QuaternionFromEuler(0, 0.3f, 0), (Vector3) {1.6f, 3.3f, 1.6f});
                R3D_DrawMeshEx(cube, whiteMat, (Vector3) {0.95f, 0.8f, 0.4f}, QuaternionFromEuler(0, -0.3f, 0), (Vector3) {1.6f, 1.6f, 1.6f});

            R3D_End();

            UI_Begin("CORNELL BOX");
                UI_Section("Scene");
                UI_Toggle("Ceiling light", &lightOn);
                UI_Slider("Light energy", &lightEnergy, 0.0f, 40.0f);
                UI_Slider("Ambient", &ambientEnergy, 0.0f, 10.0f);
                UI_Slider("Floor roughness", &floorRoughness, 0.0f, 1.0f);
                UI_Slider("Floor metalness", &floorMetalness, 0.0f, 1.0f);
                UI_Section("Probe");
                UI_Toggle("Light probe", &probeOn);
                // Each bounce is a new capture, lit by the previous one
                recapture |= UI_SliderInt("Bounces", &probe.bounces, 1, 6);
                // Changes to the light or materials are not seen by the probe until recaptured
                if (GuiButton(UI_NextRow(UI_ROW), "Recapture")) recapture = true;
                UI_Section("Screen space");
                UI_Toggle("SSAO", &ssao.enabled);
                UI_Toggle("SSGI", &ssgi.enabled);
                UI_Toggle("SSR", &ssr.enabled);
                UI_Combo("Edit", &edit, "SSAO;SSGI;SSR");
                switch (edit)
                {
                case EDIT_SSAO:
                    // Horizons are searched along 'slices' (directions) in 'steps'
                    UI_SliderInt("Slices", &ssao.sliceCount, 1, 8);
                    UI_SliderInt("Steps", &ssao.stepCount, 1, 16);
                    UI_Slider("Radius", &ssao.radius, 0.1f, 4.0f);
                    UI_Slider("Thin objects", &ssao.thinCompensation, 0.0f, 1.0f);
                    UI_Slider("Intensity", &ssao.intensity, 0.0f, 2.0f);
                    UI_Slider("Power", &ssao.power, 0.5f, 4.0f);
                    UI_SliderInt("Denoise passes", &ssao.denoisePasses, 0, 4);
                    if (GuiButton(UI_NextRow(UI_ROW), "Reset"))
                    {
                        ssao = R3D_ENV_SSAO_BASE;
                        ssao.enabled = true;
                    }
                    break;
                case EDIT_SSGI:
                    // Same search as the SSAO, but each direction keeps which parts are blocked,
                    // and the blocking surfaces, given a thickness, send their light instead
                    UI_SliderInt("Slices", &ssgi.sliceCount, 1, 8);
                    UI_Slider("Edge fade", &ssgi.edgeFade, 0.01f, 0.5f);
                    UI_Slider("Distance falloff", &ssgi.distanceFalloff, 0.0f, 4.0f);
                    UI_Slider("Normal rejection", &ssgi.normalRejection, 0.0f, 1.0f);
                    UI_Slider("Intensity", &ssgi.intensity, 0.0f, 4.0f);
                    UI_Slider("AO intensity", &ssgi.aoIntensity, 0.0f, 2.0f);
                    UI_Slider("AO power", &ssgi.aoPower, 0.5f, 4.0f);
                    UI_SliderInt("Blur passes", &ssgi.blurPasses, 0, 6);
                    if (GuiButton(UI_NextRow(UI_ROW), "Reset"))
                    {
                        ssgi = R3D_ENV_SSGI_BASE;
                        ssgi.enabled = true;
                    }
                    break;
                case EDIT_SSR:
                    UI_SliderInt("Max iterations", &ssr.maxIterations, 8, 256);
                    UI_Slider("Thickness", &ssr.thickness, 0.01f, 2.0f);
                    UI_Slider("Edge fade", &ssr.edgeFade, 0.0f, 1.0f);
                    if (GuiButton(UI_NextRow(UI_ROW), "Reset"))
                    {
                        ssr = R3D_ENV_SSR_BASE;
                        ssr.enabled = true;
                    }
                    break;
                }
                UI_Section("Debug");
                UI_Combo("Show", &output, "Scene;SSAO;SSGI;SSR;Albedo;Normal;Radiance");
            UI_End();

            UI_Hint(compare ? "Edited effect disabled" : "Drag to turn around, scroll to zoom, hold SPACE to disable the edited effect");

        EndDrawing();
    }

    R3D_UnloadProbe(probe);
    R3D_UnloadShadowMap(lightShadow);
    R3D_UnloadMesh(cube);
    R3D_UnloadMesh(wallZ);
    R3D_UnloadMesh(wallY);
    R3D_UnloadMesh(wallX);
    R3D_Close();

    CloseWindow();

    return 0;
}
