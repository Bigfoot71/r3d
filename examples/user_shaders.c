/* user_shaders.c -- The four kinds of user shaders, on a small island.
 *
 * r3d shaders are written in GLSL, but you only write the interesting part:
 * r3d inserts it into its own render passes. There are four kinds:
 *   - Surface shaders: replace parts of a material (water.glsl, dissolve.glsl)
 *   - Surface shaders for decals: same, projected onto the scene (caustics.glsl)
 *   - Sky shaders: generate a sky cubemap (sky.glsl)
 *   - Screen shaders: process the final image (outline.glsl, film.glsl)
 *
 * The shaders are in examples/resources/shaders, read them along with this file.
 */

#include <r3d/r3d.h>
#include "common.h"

int main(void)
{
    InitWindow(1280, 720, "[r3d] - User shaders");
    SetTargetFPS(60);

    R3D_Init();
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_FXAA);
    R3D_ENVIRONMENT_SET(tonemap.mode, R3D_TONEMAP_ACES);
    R3D_ENVIRONMENT_SET(bloom.mode, R3D_BLOOM_MIX);
    R3D_ENVIRONMENT_SET(bloom.intensity, 0.03f);

    // --- Sky shader ---
    // The sky shader fills a cubemap, then used like any other sky.
    // It only runs again when the sky is updated, here when the hour changes

    R3D_SkyShader* skyShader = R3D_LoadSkyShader(RESOURCES_PATH "shaders/sky.glsl");
    R3D_Cubemap sky = R3D_GenCustomSky(256, skyShader);
    R3D_AmbientMap ambient = R3D_GenAmbientMap(sky, R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION);
    R3D_ENVIRONMENT_SET(background.sky, sky);
    R3D_ENVIRONMENT_SET(ambient.map, ambient);

    R3D_Light sun = R3D_CreateDirLight((Vector3) {0, -1, 0}, WHITE, 3.0f);
    R3D_ShadowMap sunShadow = R3D_LoadShadowMap(R3D_LIGHT_DIR);

    // --- Island ---

    R3D_Mesh seaFloor = R3D_GenMeshPlane(160, 160, 1, 1);
    R3D_Mesh island = R3D_GenMeshCylinderEx(4.0f, 2.6f, 2.3f, 48, 1, false, true);
    R3D_Material sandMat = R3D_GetDefaultMaterial();
    sandMat.albedo.color = (Color) {215, 190, 140, 255};
    R3D_Material seaFloorMat = sandMat;
    seaFloorMat.albedo.color = (Color) {120, 115, 95, 255};

    // --- Surface shader: water ---
    // Assigned to a material like a texture
    // The plane is finely subdivided, the vertex stage needs vertices to shape the waves

    R3D_Mesh water = R3D_GenMeshPlane(160, 160, 320, 320);
    R3D_Material waterMat = R3D_GetDefaultMaterial();
    waterMat.transparencyMode = R3D_TRANSPARENCY_BLEND;
    waterMat.shader = R3D_LoadSurfaceShader(RESOURCES_PATH "shaders/water.glsl");

    // --- Surface shader: dissolve, applied to the materials of a model ---

    R3D_SurfaceShader* dissolve = R3D_LoadSurfaceShader(RESOURCES_PATH "shaders/dissolve.glsl");
    R3D_Model helmet = R3D_LoadModel(RESOURCES_PATH "models/DamagedHelmet.glb");
    for (int i = 0; i < helmet.materialCount; i++)
    {
        helmet.materials[i].shader = dissolve;
    }

    // --- Decal shader: caustics projected on the sea floor ---
    // 'applyColor' disabled, the floor keeps its color, the decal only adds light

    R3D_Decal caustics = R3D_DECAL_BASE;
    caustics.applyColor = false;
    caustics.uvScale = (Vector2) {100, 100};
    caustics.shader = R3D_LoadSurfaceShader(RESOURCES_PATH "shaders/caustics.glsl");

    // --- Screen shaders ---
    // Each one runs at a chosen stage of the post-processing, see R3D_ScreenShaderStage

    R3D_ScreenShader* outline = R3D_LoadScreenShader(RESOURCES_PATH "shaders/outline.glsl");
    R3D_ScreenShader* film = R3D_LoadScreenShader(RESOURCES_PATH "shaders/film.glsl");

    // --- Settings ---

    float hour = 9.0f;
    bool skyDirty = true;
    float waveHeight = 0.15f;
    float dissolveAmount = 0.0f;
    bool autoDissolve = true;
    bool causticsOn = true;
    bool outlineOn = false;
    bool filmOn = true;

    OrbitCamera orbit = {.target = {0, 0.8f, 0}, .distance = 8, .yaw = 20, .pitch = 12, .autoSpeed = 5, .maxDistance = 30};

    while (!WindowShouldClose())
    {
        Camera3D camera = OrbitCamera_Update(&orbit);
        float time = (float)GetTime();

        // The sun turns around the island from 6h (east) to 18h (west)
        float angle = (hour - 6.0f) / 12.0f * PI;
        Vector3 toSun = Vector3Normalize((Vector3) {cosf(angle), sinf(angle), 0.35f});

        if (skyDirty)
        {
            // Uniforms are set by name and address, their type is the one declared in GLSL
            R3D_SetSkyShaderUniform(skyShader, "u_sun_dir", &toSun);
            R3D_UpdateCustomSky(&sky, skyShader);
            R3D_UpdateAmbientMap(ambient, sky);
            skyDirty = false;
        }

        sun.direction = Vector3Negate(toSun);

        // A directional shadow covers the view up to 'range', the further, the blurrier.
        // It is fitted here to the island seen from the camera
        sun.range = orbit.distance + 8.0f;
        sun.energy = 3.0f * Clamp(toSun.y * 4.0f, 0.0f, 1.0f);
        sun.color = ColorLerp((Color) {255, 150, 80, 255}, (Color) {255, 245, 230, 255}, Clamp(toSun.y * 2.0f, 0.0f, 1.0f));

        if (autoDissolve) dissolveAmount = 0.5f - 0.5f * cosf(time * 0.6f);

        R3D_SetSurfaceShaderUniform(waterMat.shader, "u_wave_height", &waveHeight);
        R3D_SetSurfaceShaderUniform(dissolve, "u_amount", &dissolveAmount);

        // A chain is an array of shaders run in order
        R3D_SetScreenShaderChain(R3D_SCREEN_SHADER_STAGE_OUTPUT, &outline, outlineOn ? 1 : 0);
        R3D_SetScreenShaderChain(R3D_SCREEN_SHADER_STAGE_FINAL, &film, filmOn ? 1 : 0);

        BeginDrawing();

            R3D_Begin(camera);

                if (sun.energy > 0.0f) R3D_PushLightEx(sun, sunShadow, true);

                R3D_DrawMesh(seaFloor, seaFloorMat, (Vector3) {0, -2.0f, 0}, 1.0f);
                R3D_DrawMesh(island, sandMat, (Vector3) {0, -0.9f, 0}, 1.0f);   // Generated cylinders are centered
                R3D_DrawModelEx(helmet, (Vector3) {0, 1.1f, 0}, QuaternionFromEuler(0, 0.25f * time, 0), (Vector3) {0.9f, 0.9f, 0.9f});

                // The decal box covers the sea floor, 2 units high around it
                if (causticsOn) R3D_DrawDecalEx(caustics, (Vector3) {0, -2.0f, 0}, QuaternionIdentity(), (Vector3) {160, 2, 160});

                R3D_DrawMesh(water, waterMat, (Vector3) {0, -0.3f, 0}, 1.0f);

            R3D_End();

            UI_Begin("USER SHADERS");
                UI_Section("Sky shader");
                skyDirty |= UI_Slider("Hour", &hour, 4.5f, 19.5f);
                UI_Section("Surface shaders");
                UI_Slider("Wave height", &waveHeight, 0.0f, 0.5f);
                UI_Toggle("Auto dissolve", &autoDissolve);
                if (UI_Slider("Dissolve", &dissolveAmount, 0.0f, 1.0f)) autoDissolve = false;
                UI_Toggle("Caustics decal", &causticsOn);
                UI_Section("Screen shaders");
                UI_Toggle("Outline (output stage)", &outlineOn);
                UI_Toggle("Film (final stage)", &filmOn);
            UI_End();

        EndDrawing();
    }

    // Remove the screen shaders from the chains before unloading them
    R3D_SetScreenShaderChain(R3D_SCREEN_SHADER_STAGE_OUTPUT, NULL, 0);
    R3D_SetScreenShaderChain(R3D_SCREEN_SHADER_STAGE_FINAL, NULL, 0);
    R3D_UnloadScreenShader(film);
    R3D_UnloadScreenShader(outline);
    R3D_UnloadSurfaceShader(caustics.shader);
    R3D_UnloadSurfaceShader(waterMat.shader);
    R3D_UnloadModel(helmet, true);
    R3D_UnloadSurfaceShader(dissolve);
    R3D_UnloadSkyShader(skyShader);
    R3D_UnloadShadowMap(sunShadow);
    R3D_UnloadAmbientMap(ambient);
    R3D_UnloadCubemap(sky);
    R3D_UnloadMesh(water);
    R3D_UnloadMesh(island);
    R3D_UnloadMesh(seaFloor);
    R3D_Close();

    CloseWindow();

    return 0;
}
