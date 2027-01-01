/* post_processing.c -- The camera side of rendering: bloom, depth of field, exposure, color.
 *
 * r3d renders in "HDR" so light values are not limited to 1.0, a neon tube can be a hundred
 * times brighter than a wall. Post-processing turns this physical image into the final
 * picture, the way a camera and its lens would:
 *   bloom -> depth of field -> exposure -> tonemapping -> color grading -> anti-aliasing
 */

#include <r3d/r3d.h>
#include "common.h"

#define NEON_COUNT 10

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Post-processing");
    SetTargetFPS(60);

    R3D_Init();
    R3D_Environment* env = R3D_GetEnvironment(NULL);
    R3D_TextureSampler sampler = R3D_TEXTURE_SAMPLER_BASE;
    sampler.anisotropy = 8.0f;
    R3D_SetDefaultTextureSampler(sampler);

    env->background.color = (Color) {4, 4, 8, 255};
    env->ambient.color = (Color) {10, 10, 16, 255};

    // Screen space reflections, for the glossy floor
    env->ssr.enabled = true;

    // --- Scene: a helmet surrounded by neon tubes, on a glossy floor ---

    R3D_Model helmet = R3D_LoadModel(RESOURCES_PATH "models/DamagedHelmet.glb");

    R3D_Mesh floor = R3D_GenMeshPlane(60, 60, 1, 1);
    R3D_Material floorMat = R3D_GetDefaultMaterial();
    floorMat.albedo.color = (Color) {70, 70, 78, 255};
    floorMat.orm.roughness = 0.2f;

    // Emission is light given off by the surface itself
    // Its energy can go well above 1.0, and bloom spreads this excess around
    R3D_Mesh tube = R3D_GenMeshCylinder(0.06f, 3.0f, 16);
    R3D_Material neonMats[NEON_COUNT];
    R3D_Light neonLights[NEON_COUNT];
    Vector3 neonPositions[NEON_COUNT];

    for (int i = 0; i < NEON_COUNT; i++)
    {
        float angle = 2.0f * PI * i / NEON_COUNT;
        float radius = (i % 2) ? 4.0f : 7.0f;
        Color color = ColorFromHSV(190.0f + 130.0f * (i % 3) / 2.0f, 0.8f, 1.0f);

        neonPositions[i] = (Vector3) {radius * cosf(angle), -1.0f, radius * sinf(angle)};

        neonMats[i] = R3D_GetDefaultMaterial();
        neonMats[i].albedo.color = BLACK;
        neonMats[i].emission.color = color;
        neonMats[i].emission.energy = 8.0f;

        // Emission does not light other objects: each tube also holds a light
        neonLights[i] = R3D_CreateOmniLight(Vector3Add(neonPositions[i], (Vector3) {0, 1.5f, 0}), 8.0f, color, 3.0f);
    }

    // A spot light above the helmet, like in a showroom
    R3D_Light spot = R3D_CreateSpotLight((Vector3) {0, 6, 2}, (Vector3) {0, -6, -2}, 15.0f, (Color) {255, 235, 210, 255}, 8.0f);
    spot.outerCutOff = 25.0f;
    spot.innerCutOff = 15.0f;
    R3D_ShadowMap spotShadow = R3D_LoadShadowMap(R3D_LIGHT_SPOT, 2048);
    spotShadow.softness = 0.02f;

    // --- Settings ---

    int bloomMode = R3D_BLOOM_MIX;
    float bloomIntensity = 0.3f, bloomRadius = 0.3f, bloomScatter = 0.5f, bloomThreshold = 0.0f;
    bool dof = true;
    float focusDistance = 5.0f, focusScale = 1.5f, maxBlur = 16.0f;
    bool autoExposure = false;
    float exposure = 1.0f;
    int tonemap = R3D_TONEMAP_AGX;
    float brightness = 1.0f, contrast = 1.05f, saturation = 1.1f;
    int aaMode = R3D_ANTI_ALIASING_MODE_SMAA;
    float renderScale = 1.0f;
    int upscale = R3D_UPSCALE_BICUBIC;

    OrbitCamera orbit = {.target = {0, 0, 0}, .distance = 5, .yaw = 20, .pitch = 8, .autoSpeed = 6};

    while (!WindowShouldClose())
    {
        Camera3D camera = OrbitCamera_Update(&orbit);
        float time = (float)GetTime();

        // Bloom: pixels brighter than 'threshold' glow, up to 'radius' (a fraction of the image height)
        // 'scatter' gives more light to the wide glows or to the tight ones
        env->bloom.mode = bloomMode;
        env->bloom.intensity = bloomIntensity;
        env->bloom.radius = bloomRadius;
        env->bloom.scatter = bloomScatter;
        env->bloom.threshold = bloomThreshold;

        // Depth of field: what is away from the focus distance gets blurred,
        // a smaller 'focusScale' narrows the sharp zone
        env->dof.mode = dof ? R3D_DOF_ENABLED : R3D_DOF_DISABLED;
        env->dof.focusPoint = focusDistance;
        env->dof.focusScale = focusScale;
        env->dof.maxBlurSize = maxBlur;

        // Exposure scales the brightness of the whole image
        // Auto exposure measures the image and adapts over time, like an eye
        env->autoExposure.enabled = autoExposure;
        env->tonemap.exposure = exposure;
        env->tonemap.mode = tonemap;

        // Color grading, on the final colors
        env->colorGrading.brightness = brightness;
        env->colorGrading.contrast = contrast;
        env->colorGrading.saturation = saturation;

        // Viewport settings (NULL is the default viewport)
        // Rendering fewer pixels than the window has, then upscaling them, is faster but a bit blurrier
        // TAA blends the frames over time, with 'Nearest' it also upscales them itself (temporal upscaling)
        R3D_SetAntiAliasingMode(NULL, aaMode);
        R3D_SetRenderSize(NULL, (int)(GetRenderWidth() * renderScale), (int)(GetRenderHeight() * renderScale));
        R3D_SetUpscaleMode(NULL, upscale);

        BeginDrawing();

            R3D_Begin(camera);

                R3D_PushLightEx(spot, spotShadow, true);

                for (int i = 0; i < NEON_COUNT; i++)
                {
                    R3D_PushLight(neonLights[i]);
                    R3D_DrawMesh(tube, neonMats[i], neonPositions[i], 1.0f);
                }

                R3D_DrawMesh(floor, floorMat, (Vector3) {0, -1.0f, 0}, 1.0f);
                // The helmet moves by itself, so a motion key lets the TAA follow it instead of smearing it
                R3D_SetMotionKey((uintptr_t)&helmet);
                R3D_DrawModelEx(helmet, (Vector3) {0, 0.1f * sinf(time), 0}, QuaternionFromEuler(0, 0.3f * time, 0), Vector3One());

            R3D_End();

            UI_Begin("POST-PROCESSING");
                UI_Section("Bloom");
                UI_Combo("Mode", &bloomMode, "Disabled;Mix;Additive;Screen");
                UI_Slider("Intensity", &bloomIntensity, 0.0f, 1.0f);
                UI_Slider("Radius", &bloomRadius, 0.0f, 1.0f);
                UI_Slider("Scatter", &bloomScatter, 0.0f, 1.0f);
                UI_Slider("Threshold", &bloomThreshold, 0.0f, 4.0f);
                UI_Section("Depth of field");
                UI_Toggle("Enabled", &dof);
                UI_Slider("Focus distance", &focusDistance, 0.5f, 15.0f);
                UI_Slider("Focus depth", &focusScale, 0.1f, 5.0f);
                UI_Slider("Max blur", &maxBlur, 0.0f, 30.0f);
                UI_Section("Exposure and color");
                UI_Toggle("Auto exposure", &autoExposure);
                UI_Slider("Exposure", &exposure, 0.1f, 4.0f);
                UI_Combo("Tonemap", &tonemap, "Linear;Reinhard;Filmic;ACES;AgX");
                UI_Slider("Brightness", &brightness, 0.5f, 1.5f);
                UI_Slider("Contrast", &contrast, 0.5f, 1.5f);
                UI_Slider("Saturation", &saturation, 0.0f, 2.0f);
                UI_Section("Output");
                UI_Combo("Anti-aliasing", &aaMode, "None;FXAA;SMAA;TAA");
                UI_Slider("Render scale", &renderScale, 0.25f, 1.0f);
                UI_Combo("Upscale", &upscale, "Nearest;Linear;Bicubic;FSR");
                UI_Text("With TAA, Nearest is a temporal upscaling");
            UI_End();

        EndDrawing();
    }

    R3D_UnloadShadowMap(spotShadow);
    R3D_UnloadModel(helmet, true);
    R3D_UnloadMesh(tube);
    R3D_UnloadMesh(floor);
    R3D_Close();

    CloseWindow();

    return 0;
}
